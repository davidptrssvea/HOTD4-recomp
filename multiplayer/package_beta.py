"""Run in the beta checkout after freezing the Windows launcher."""
from pathlib import Path
import hashlib,json,zipfile
root=Path(__file__).resolve().parents[1]
def sha(data):
    return hashlib.sha256(data).hexdigest()
def package():
    manifest=json.loads((root/'package-manifest.json').read_bytes())
    files={}
    for entry in manifest['files']:
        name=Path(entry['path'])
        assert not name.is_absolute() and '..' not in name.parts
        assert name.parts[0] in ('tools','source','Setup.cmd','setup.ps1')
        data=(root/name).read_bytes()
        assert sha(data)==entry['sha256'],name
        assert not data.startswith((b'MZ',b'\x7fELF'))
        files[name.as_posix()]=data
    for name in ('package-manifest.json','ONLINE.md'):
        files[name]=(root/name).read_bytes()
    for folder in ('multiplayer','notices'):
        for p in (root/folder).glob('*'):
            if p.is_file() and p.suffix in ('.py','.txt','.md'):
                files[p.relative_to(root).as_posix()]=p.read_bytes()
    frozen=root/'dist/HOTD4 Online'
    files['HOTD4 Online.exe']=(frozen/'HOTD4 Online.exe').read_bytes()
    for p in (frozen/'_internal').rglob('*'):
        if p.is_file():
            files[p.relative_to(frozen).as_posix()]=p.read_bytes()
    assert '_internal/iroh/iroh_ffi.dll' in files
    out=root.parent/'HOTD4-Online-v1.3.44-beta.4.zip'
    with zipfile.ZipFile(out,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as z:
        for name,data in sorted(files.items()):
            assert not set(Path(name).parts)&{'game','disk0','runs','generated','build','.git','Beta'}
            assert Path(name).suffix.lower() not in ('.sfd','.elf','.obj','.bin','.adx','.dds','.iso','.log')
            assert not name.endswith('.exe') or name=='HOTD4 Online.exe'
            # ZIP timestamps have no time zone. Keep source dates safely in
            # the past, even when the archive crosses the date line.
            entry=zipfile.ZipInfo('HOTD4-Online/'+name,(2020,1,1,0,0,0))
            entry.external_attr=0o100644<<16
            z.writestr(entry,data,compress_type=zipfile.ZIP_DEFLATED,compresslevel=6)
    with zipfile.ZipFile(out) as z:
        assert z.testzip() is None
        assert len(z.namelist())==len(files)
        assert all(i.date_time==(2020,1,1,0,0,0) for i in z.infolist())
        for name,data in files.items():
            assert z.read('HOTD4-Online/'+name)==data
    checksum=sha(out.read_bytes())+'  '+out.name+'\n'
    (out.parent/'HOTD4-Online-SHA256.txt').write_bytes(checksum.encode())
    print(len(files),out.stat().st_size,checksum)
if __name__=='__main__':
    package()
