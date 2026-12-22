"""Package the Qt desktop clients and Linux connection helper without installing them on the build machine."""
from pathlib import Path
import argparse
import io
import plistlib
import shutil
import stat
import struct
import subprocess
import tarfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / 'build' / 'release' / 'qt'
MAC = ROOT / '.cache/tools/portable/qtmac'
MODULES = ('QtCore','QtDBus','QtGui','QtWidgets')
DIST = ROOT / 'dist'
PACK = ROOT / 'packaging'
VERSION = '1.4.0'

def pack_tar(entries):
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode='w:gz', format=tarfile.GNU_FORMAT) as tar:
        dirs = set()
        for name in entries:
            for parent in Path(name).parents:
                if parent.as_posix() != '.':
                    dirs.add(parent.as_posix())
        for name in sorted(dirs):
            item = tarfile.TarInfo('./' + name)
            item.type = tarfile.DIRTYPE
            item.mode = 0o755
            item.uname = item.gname = 'root'
            tar.addfile(item)
        for name, (mode, data) in sorted(entries.items()):
            item = tarfile.TarInfo('./' + name)
            item.mode = mode
            item.size = len(data)
            item.uname = item.gname = 'root'
            tar.addfile(item, io.BytesIO(data))
    return buf.getvalue()

def debian():
    linux = BIN / 'linux-amd64'
    files = {
        'usr/bin/squadlink': (0o755, (linux / 'squadlink').read_bytes()),
        'usr/libexec/squadlink-link': (0o755, (BIN.parent / 'portable/linux-amd64/squadlink-link').read_bytes()),
        'usr/share/applications/squadlink.desktop': (0o644, (PACK / 'squadlink.desktop').read_bytes()),
        'usr/share/icons/hicolor/128x128/apps/squadlink.png': (0o644, (PACK / 'squadlink.png').read_bytes()),
        'usr/share/doc/squadlink/DesktopAcceptance.md': (0o644, (ROOT / 'docs/DesktopAcceptance.md').read_bytes()),
        'usr/share/doc/squadlink/Desktop.md': (0o644, (ROOT / 'docs/Desktop.md').read_bytes()),
        'usr/share/doc/squadlink/copyright': (0o644, (ROOT / 'LICENSE').read_bytes()),
        'usr/share/doc/squadlink/libsodium.txt': (0o644, (ROOT / '3rdparty/libsodium/LICENSE').read_bytes())
    }
    ctl = f"""Package: squadlink
Version: {VERSION}
Architecture: amd64
Section: net
Priority: optional
Maintainer: SquadLink maintainers <noreply@users.noreply.github.com>
Installed-Size: {sum((len(d)+1023)//1024 for _,d in files.values())}
Depends: curl, wireguard-tools, iproute2, iputils-ping, pkexec | policykit-1, libc6 (>= 2.35), libstdc++6, libgcc-s1, libqt6core6 (>= 6.4) | libqt6core6t64 (>= 6.4), libqt6gui6 (>= 6.4) | libqt6gui6t64 (>= 6.4), libqt6widgets6 (>= 6.4) | libqt6widgets6t64 (>= 6.4), qt6-qpa-plugins
Recommends: fonts-noto-cjk, openssh-client
Description: Private WireGuard game network for up to seven devices
 Device-bound invitations, split routing, member list and per-player ping.
"""
    package = DIST / f'squadlink_{VERSION}_amd64.deb'
    with package.open('wb') as out:
        out.write(b'!<arch>\n')
        for name, data in [('debian-binary', b'2.0\n'),
                           ('control.tar.gz', pack_tar({'control': (0o644, ctl.encode())})),
                           ('data.tar.gz', pack_tar(files))]:
            out.write(f'{name:<16}{0:<12}{0:<6}{0:<6}100644  {len(data):<10}\x60\n'.encode())
            out.write(data)
            if len(data) % 2:
                out.write(b'\n')
    print(package.name)

def universal():
    # FAT_MAGIC with two non-overlapping, 16 KiB aligned Mach-O slices.
    output = bytearray(struct.pack('>II', 0xcafebabe, 2) + bytes(40))
    for i, (arch, cpu) in enumerate([('macos-x64', 0x01000007),('macos-arm64', 0x0100000c)]):
        data = (BIN / arch / 'squadlink').read_bytes()
        magic, actual, sub = struct.unpack_from('<III', data)
        if (magic, actual) != (0xfeedfacf, cpu):
            raise ValueError('Unexpected Mach-O architecture')
        output += bytes(-len(output) % (1 << 14))
        struct.pack_into('>IIIII', output, 8 + i*20, cpu, sub, len(output), len(data), 14)
        output += data
    return output

def macos(signer):
    import tempfile
    # A fresh bundle prevents stale files from entering the signed archive.
    with tempfile.TemporaryDirectory(dir=BIN, prefix='bundle-') as tmp:
        app = Path(tmp) / 'SquadLink.app'
        contents = app / 'Contents'
        (contents / 'MacOS').mkdir(parents=True)
        (contents / 'Resources').mkdir()
        plist = (PACK / 'Info.plist').read_bytes()
        assert plistlib.loads(plist)['CFBundleShortVersionString'] == VERSION
        (contents / 'Info.plist').write_bytes(plist)
        (contents / 'Resources/SquadLink.icns').write_bytes((PACK / 'SquadLink.icns').read_bytes())
        (contents / 'Resources/qt.conf').write_bytes(b'[Paths]\nPlugins=PlugIns\nLibraries=Frameworks\n')
        # Versioned framework layout. Create the relative symlinks in the ZIP
        # so Windows package builders do not need symlink privileges.
        links = {}
        binaries = set()
        for name in MODULES:
            bundle = name + '.framework'
            version = Path(bundle) / 'Versions/A'
            src, dst = MAC / 'lib' / version, contents / 'Frameworks' / version
            (dst / 'Resources').mkdir(parents=True)
            for resource in (src / 'Resources').iterdir():
                if resource.suffix in ('.plist', '.xcprivacy'):
                    shutil.copyfile(resource, dst / 'Resources' / resource.name)
            shutil.copyfile(src / name, dst / name)
            binaries.add(dst / name)
            # Give rcodesign the same bundle entry points on Windows as the
            # symlinks will provide on macOS. Only the versioned data ships.
            facade = dst.parents[1]
            (facade / 'Resources').mkdir()
            shutil.copyfile(dst / 'Resources/Info.plist', facade / 'Resources/Info.plist')
            subprocess.run([signer,'sign','--timestamp-url','none',str(dst)],check=True)
            shutil.copyfile(dst / name, facade / name)
            prefix = 'SquadLink.app/Contents/Frameworks/' + bundle + '/'
            links[prefix + 'Versions/Current'] = 'A'
            for entry in ('Resources',name):
                links[prefix + entry] = 'Versions/Current/' + entry
        for plugin in ('platforms/libqcocoa.dylib', 'imageformats/libqico.dylib'):
            dest = contents / 'PlugIns' / plugin
            dest.parent.mkdir(parents=True,exist_ok=True)
            shutil.copyfile(MAC / 'plugins' / plugin, dest)
            binaries.add(dest)
        exe = contents / 'MacOS/SquadLink'
        exe.write_bytes(universal())
        exe.chmod(0o755)
        subprocess.run([signer,'sign','--timestamp-url','none',str(app)],check=True)
        dest = DIST / f'SquadLink-{VERSION}-macOS-universal.zip'
        files = [(p.relative_to(tmp).as_posix(),p) for p in sorted(app.rglob('*')) if p.is_file()
                 and ('Frameworks' not in p.parts or 'Versions' in p.parts)]
        files += [('Desktop.md',ROOT/'docs/Desktop.md'), ('DesktopAcceptance.md',ROOT/'docs/DesktopAcceptance.md'),
                  ('LICENSE',ROOT/'LICENSE'),
                  ('libsodium-LICENSE.txt',ROOT/'3rdparty/libsodium/LICENSE'),
                  ('Qt-LGPL-3.0.txt',PACK/'Qt-LGPL-3.0.txt'),
                  ('Qt-GPL-3.0.txt',PACK/'Qt-GPL-3.0.txt'),
                  ('Qt-NOTICE.txt',PACK/'Qt-NOTICE.txt')]
        with zipfile.ZipFile(dest, 'w', compression=zipfile.ZIP_DEFLATED) as z:
            for name,p in files:
                info = zipfile.ZipInfo(name)
                info.create_system = 3
                info.external_attr = (stat.S_IFREG | (0o755 if p == exe or p in binaries else 0o644)) << 16
                z.writestr(info, p.read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
            for name,target in links.items():
                info = zipfile.ZipInfo(name)
                info.create_system = 3
                info.external_attr = (stat.S_IFLNK | 0o777) << 16
                z.writestr(info,target)
        print(dest.name)

if __name__ == '__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--rcodesign', required=True)
    opts=parser.parse_args()
    DIST.mkdir(exist_ok=True)
    debian()
    macos(opts.rcodesign)
