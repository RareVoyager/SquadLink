# SPDX-License-Identifier: LicenseRef-MITNC-1.0
"""Extract verified Qt build inputs into the project cache on a Windows build host."""
import hashlib
import io
from pathlib import Path
import shutil
import struct
import subprocess
import tarfile

CACHE = Path(__file__).resolve().parents[1] / '.cache/tools/portable'
QT_BASE = ('https://download.qt.io/online/qtsdkrepository/mac_x64/desktop/qt6_683/qt6_683/'
           'qt.qt6.683.clang_64/6.8.3-0-202503201723qtbase-MacOS-MacOS_14-Clang-MacOS-MacOS_14-X86_64-ARM64.7z')
QT_HASH = 'c4dfc40f1be702eaa08e08cf87a749c44c55e5eb09e46a7933f18ab4b7ca7ac7'
DEBIAN = {
    'pool/main/g/gcc-12/libgcc-s1_12.2.0-14+deb12u1_amd64.deb':
        '3016e62cb4b7cd8038822870601f5ed131befe942774d0f745622cc77d8a88f7',
    'pool/main/g/gcc-12/libstdc++-12-dev_12.2.0-14+deb12u1_amd64.deb':
        'd28def6c23630432b57cb38a4c2fd67a79d4e0484027386ca6e8d6005c3d7a73',
    'pool/main/g/gcc-12/libstdc++6_12.2.0-14+deb12u1_amd64.deb':
        '5cd3171216d4ab0fc911cfe9c35509bf2dd8f47761c43b7f6a4296701551a24d',
    'pool/main/g/glibc/libc6-dev_2.36-9+deb12u14_amd64.deb':
        '0218fc2befcd784c1b0c6292c0a137ce89fad054efaa579ad083bee0f2c01aae',
    'pool/main/libs/libsodium/libsodium-dev_1.0.18-1+deb12u1_amd64.deb':
        '96c76e95027592650b20987ceef189aa70c614dff3e6ec13c09b786149145700',
    'pool/main/l/linux/linux-libc-dev_6.1.176-1_amd64.deb':
        '8bb258735b9dffbb111da778ebdd024750878e435ffd9dfcadcb6762ede6b4cf',
    'pool/main/q/qt6-base/libqt6core6_6.4.2+dfsg-10_amd64.deb':
        '2849e8e686c3f7a1b60ad30373b64d6be33003f4b80953eacf331901c20beeb7',
    'pool/main/q/qt6-base/libqt6gui6_6.4.2+dfsg-10_amd64.deb':
        '02db1806a6e627b4d6d6f74fc96bee30c325b9a9df15b8550e8cc663daac83af',
    'pool/main/q/qt6-base/libqt6widgets6_6.4.2+dfsg-10_amd64.deb':
        '613798b4606180df081343d28facd77ecf7c14d46712dd5bdd640886cb3fd0c8',
    'pool/main/q/qt6-base/qt6-base-dev_6.4.2+dfsg-10_amd64.deb':
        '6dd109236a612ab8f4acde31c6b7f71ef566ac66cd3b0b77d4d5114ba589ca5f',
}


def fetch(url, path, digest):
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists():
        partial = path.with_suffix('.part')
        subprocess.run(['curl.exe', '--fail', '--location', '--retry', '2',
                        '--proto', '=https', '--proto-redir', '=https', '--output', str(partial), url],
                       check=True)
        if hashlib.sha256(partial.read_bytes()).hexdigest() != digest:
            raise ValueError('Unexpected download digest for ' + url)
        partial.replace(path)
    if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
        raise ValueError('Unexpected cached digest for ' + path.name)
    return path


def prepare_mac():
    mac = CACHE / 'qtmac'
    archive = fetch(QT_BASE, mac / 'qtbase.7z', QT_HASH)
    modules = ['QtCore', 'QtGui', 'QtDBus', 'QtWidgets']
    plugins = ['plugins/platforms/libqcocoa.dylib', 'plugins/imageformats/libqico.dylib']
    wanted = [f'lib/{name}.framework/Versions/A' for name in modules] + plugins
    # Use actual versioned files only. Windows does not need to unpack framework symlinks.
    if not all((mac / item).exists() for item in wanted):
        subprocess.run(['tar.exe', '-xf', str(archive), '-C', str(mac), *wanted], check=True)
    for name in modules:
        framework = mac / 'lib' / (name+'.framework') / 'Versions/A'
        shutil.copytree(framework / 'Headers', mac / 'include' / name, dirs_exist_ok=True)
        data = (framework / name).read_bytes()
        if struct.unpack_from('>II', data) != (0xcafebabe, 2):
            raise ValueError('Expected universal Qt framework')
        for i in range(2):
            cpu, _, pos, size, _ = struct.unpack_from('>5I', data, 8 + i*20)
            dest = mac / {0x0100000c:'macos-arm64', 0x01000007:'macos-x64'}[cpu]
            dest.mkdir(exist_ok=True)
            (dest / (name+'.dylib')).write_bytes(data[pos:pos+size])


def payload(path):
    data = path.read_bytes()
    pos = 8
    while pos < len(data):
        name = data[pos:pos+16].strip()
        size = int(data[pos+48:pos+58])
        pos += 60
        if name.startswith(b'data.tar.'):
            return tarfile.open(fileobj=io.BytesIO(data[pos:pos+size]))
        pos += size + size % 2
    raise ValueError('Missing .deb payload: ' + str(path))


def prepare_linux():
    root = CACHE / 'qtlinux'
    sysroot = root / 'sysroot'
    lib = 'usr/lib/x86_64-linux-gnu/'
    for path, digest in DEBIAN.items():
        name = Path(path).name.split('_')[0] + '.deb'
        archive = fetch('https://deb.debian.org/debian/' + path, root / 'pkgs' / name, digest)
        with payload(archive) as tar:
            for entry in tar:
                relative = entry.name.removeprefix('./')
                if not entry.isfile() or '..' in relative or not relative.startswith((
                        'usr/include/', lib+'libQt6', lib+'libstdc++', lib+'libsodium.a',
                        'lib/x86_64-linux-gnu/libgcc_s.so.1')):
                    continue
                dest = sysroot / relative
                if dest.name == 'libgcc_s.so.1':
                    dest = sysroot / lib / dest.name
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(tar.extractfile(entry).read())
                if relative.endswith('.so.6.4.2') or '/libstdc++.so.6.' in relative:
                    shutil.copyfile(dest, dest.with_name(dest.name.split('.so')[0]+'.so'))


if __name__ == '__main__':
    prepare_mac()
    prepare_linux()
