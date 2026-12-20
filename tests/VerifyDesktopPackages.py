"""Verify SquadLink distributions without launching an app or changing host networking."""
from pathlib import Path
import io, plistlib, struct, tarfile, zipfile

root = Path(__file__).resolve().parents[1]
out = root / "dist"
def ar_members(file):
    data = file.read_bytes()
    assert data[:8] == b"!<arch>\n"
    pos = 8
    while pos < len(data):
        name = data[pos:pos+16].decode().rstrip(" /")
        size = int(data[pos+48:pos+58])
        assert data[pos+58:pos+60] == b"\x60\n"
        pos += 60
        yield name, data[pos:pos+size]
        pos += size + size%2

def verify_elf(data, gui):
    assert data[:6] == b"\x7fELF\x02\x01" and struct.unpack_from("<H",data,18)[0] == 62
    base, = struct.unpack_from("<Q", data,32)
    size,n = struct.unpack_from("<HH", data,54)
    dynamic = any(struct.unpack_from("<I",data,base+size*i)[0] == 3 for i in range(n))
    assert dynamic == gui
    if gui:
        for lib in (b'libQt6Core.so.6',b'libQt6Gui.so.6',b'libQt6Widgets.so.6'):
            assert lib in data
        assert b'/usr/bin/zenity' not in data

def verify_adhoc(arch, start, length, files):
    # A local ad hoc signature has a CodeDirectory. It carries no developer certificate.
    from hashlib import sha256
    blob = arch[start:start+length]
    count = struct.unpack_from('>I', blob, 8)[0]
    entries = {}
    for j in range(count):
        kind, offset = struct.unpack_from('>II', blob, 12+j*8)
        size = struct.unpack_from('>I', blob, offset+4)[0]
        entries[kind] = blob[offset:offset+size]
    cd = entries[0]
    magic, size, version, flags, hashes, ident, specials, pages, limit, width, algo, _, shift = struct.unpack_from('>9I4B', cd)
    assert magic == 0xfade0c02 and flags & 2 and algo == 2 and width == 32
    if 'Info.plist' in files:
        assert cd[ident:].split(b'\0')[0].decode() == plistlib.loads(files['Info.plist'])['CFBundleIdentifier']
    assert limit == start and pages == (limit + (1<<shift)-1) >> shift
    slots = [(2, entries[2])]
    if files:
        assert specials == 3
        info = files.get('Info.plist') or files['Resources/Info.plist']
        slots += [(1, info), (3, files['_CodeSignature/CodeResources'])]
    for slot, contents in slots:
        assert sha256(contents).digest() == cd[hashes-slot*width:hashes-(slot-1)*width]
    for i in range(pages):
        page = arch[i<<shift:min((i+1)<<shift,limit)]
        assert sha256(page).digest() == cd[hashes+i*width:hashes+(i+1)*width]
    if files:
        for name, meta in plistlib.loads(files['_CodeSignature/CodeResources'])['files2'].items():
            if 'hash2' in meta:
                assert sha256(files[name]).digest() == meta['hash2']
    return sha256(cd).digest()[:20]

def verify_mach(data,files,contents,main=False):
    hashes = []
    assert struct.unpack_from(">II",data)==(0xcafebabe,2)
    for i,cpu in enumerate((0x01000007,0x0100000c)):
        actual,sub,offset,size,power=struct.unpack_from(">IIIII",data,8+i*20)
        assert actual==cpu and offset%(1<<power)==0
        arch=data[offset:offset+size]
        assert len(arch)==size and struct.unpack_from("<II",arch)==(0xfeedfacf,cpu)
        p, signed, dylibs=32,False,[]
        for _ in range(struct.unpack_from("<I",arch,16)[0]):
            kind,n=struct.unpack_from("<II",arch,p)
            if kind==0x1d:
                start,length=struct.unpack_from("<II",arch,p+8)
                assert arch[start:start+4]==bytes.fromhex('fade0cc0') and start+length<=len(arch)
                hashes.append(verify_adhoc(arch,start,length,files))
                signed=True
            if kind==0x32:
                platform,minimum = struct.unpack_from("<II",arch,p+8)
                assert platform==1 and minimum <= 0xc0000
            if kind in (0xc,0x80000018,0x8000001f):
                j=struct.unpack_from("<I",arch,p+8)[0]
                dylibs.append(arch[p+j:p+n].split(b'\0')[0].decode())
            p+=n
        assert signed and dylibs
        for lib in dylibs:
            if lib.startswith(('/usr/lib/','/System/')):
                continue
            assert lib.startswith('@rpath/') and 'Frameworks/'+lib[7:] in contents, lib
        if main:
            assert b'@executable_path/../Frameworks\0' in arch
            assert any('QtWidgets.framework' in lib for lib in dylibs)
    return hashes

deb = dict(ar_members(out / 'squadlink_1.4.0_amd64.deb'))
assert deb['debian-binary']==b'2.0\n'
with tarfile.open(fileobj=io.BytesIO(deb['control.tar.gz'])) as t:
    ctl=t.extractfile('./control').read()
    assert b'qt6-qpa-plugins' in ctl and b'libqt6widgets6' in ctl and b'zenity' not in ctl
    assert b'Architecture: amd64' in ctl and b'wireguard-tools' in ctl and b'pkexec' in ctl
with tarfile.open(fileobj=io.BytesIO(deb['data.tar.gz'])) as t:
    for item in t:
        assert (item.name == './usr' and item.isdir()) or item.name.startswith('./usr/')
        assert (item.isdir() or item.isfile()) and '..' not in Path(item.name).parts and item.uid==item.gid==0
        assert not (item.mode & 0o6022)
    for exe in ('./usr/bin/squadlink','./usr/libexec/squadlink-link'):
        assert t.getmember(exe).mode==0o755
        verify_elf(t.extractfile(exe).read(),exe=='./usr/bin/squadlink')
    assert b'Exec=/usr/bin/squadlink gui' in t.extractfile('./usr/share/applications/squadlink.desktop').read()
print('Debian amd64 Qt client and static helper OK')
with zipfile.ZipFile(out / 'SquadLink-1.4.0-macOS-universal.zip') as z:
    assert z.testzip() is None
    base='SquadLink.app/Contents/'
    info=plistlib.loads(z.read(base+'Info.plist'))
    assert info['CFBundleShortVersionString']=='1.4.0'
    assert base+'_CodeSignature/CodeResources' in z.namelist()
    exe=base+'MacOS/'+info['CFBundleExecutable']
    assert (z.getinfo(exe).external_attr>>16)&0o777 == 0o755
    contents={n[len(base):]:z.read(n) for n in z.namelist() if n.startswith(base)}
    verify_mach(z.read(exe),contents,contents,True)
    assert contents['Resources/qt.conf']==b'[Paths]\nPlugins=PlugIns\nLibraries=Frameworks\n'
    nested=plistlib.loads(contents['_CodeSignature/CodeResources'])['files2']
    for module in ('QtCore','QtGui','QtDBus','QtWidgets'):
        name='Frameworks/'+module+'.framework'
        folder=name+'/Versions/A/'
        assert contents[name+'/Versions/Current']==b'A'
        assert contents[name+'/'+module]==('Versions/Current/'+module).encode()
        sub={k[len(folder):]:v for k,v in contents.items() if k.startswith(folder)}
        assert nested[name]['cdhash'] in verify_mach(sub[module],sub,contents)
    for name in ('PlugIns/platforms/libqcocoa.dylib','PlugIns/imageformats/libqico.dylib'):
        assert nested[name]['cdhash'] in verify_mach(contents[name],{},contents)
    print('macOS x64 + arm64 app, Qt frameworks, plugins, ad hoc code pages and dependencies OK')
    assert all(not n.endswith(('.key','.conf','.slv','.plan','.bin','sync.host')) for n in z.namelist() if n!=base+'Resources/qt.conf')
