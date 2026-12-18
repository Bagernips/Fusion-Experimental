"""Private benchmark only. Select one of the installed menu scenes in a disposable app view."""
from pathlib import Path
import sys,tempfile,shutil,hashlib,struct
from contextlib import contextmanager
def select(config,scene):
    if not __debug__:raise RuntimeError('Checks required')
    b=config.read_bytes()
    assert hashlib.sha256(b).hexdigest()=='c7de5a293ffeab947502e3a90444ad904d5460a00af8bcfe1ceacaa559a44aa5'
    key=b'ContinueLobbyObjectives\0'
    assert b.count(key)==1
    start=b.index(key)-0x4b
    def u(i):return struct.unpack_from('<I',b,i)[0]
    def name(i):
        j=start+u(i)
        return b[j:b.index(b'\0',j)].decode('ascii')
    def node(p,n):
        assert u(p)==0x3150044 and u(p+4)==n
        a=p+12+n*8
        return [name(a+4*i) for i in range(n)],a+n*4,p+12+u(p+8)
    root=b.index(b'LobbyConfig\0',start)
    fields,pos,_=node(b.index(b'\x44\x00\x15\x03',root,root+42),5)
    assert fields[0]=='ContinueLobbyObjectives'
    tags,pos,_=node(pos+4,3)
    assert tags==['HashMap_Active','HashMap_Elements','HashMap_Order']
    ids,flags,end=node(pos+4,7)
    assert b[flags:flags+7]==b'\1'*7
    other,pos,limit=node(end+4,7)
    assert ids==other
    labels=[]
    for _ in ids:
        fields,q,pos=node(pos+4,4)
        assert fields==['Checkpoint','Mission','MissionLocks','Objective']
        labels.append(b[q+16:q+16+u(q)].decode('ascii'))
    assert pos==limit and labels.count('CHK_GP_LOBBY_'+scene)==1
    chosen=labels.index('CHK_GP_LOBBY_'+scene)
    out=b[:flags]+bytes(int(i==chosen) for i in range(7))+b[flags+7:]
    assert len(out)==len(b) and sum(b[flags:flags+7])-sum(out[flags:flags+7])==6
    return out,hex(int(ids[chosen],16))
@contextmanager
def locked(game,scene,base):
    game=game.resolve()
    src=game.parent
    config=src/'d/0/config'
    data,lobby=select(config,scene)
    assert base.resolve().is_relative_to(Path(__file__).resolve().parent)
    with tempfile.TemporaryDirectory(dir=base,prefix='local-view-') as temp:
        root=Path(temp).resolve()
        assert root.parent==base.resolve() and not root.is_relative_to(src)
        for f in src.rglob('*'):
            assert f.resolve().is_relative_to(src) and not f.is_symlink()
            dest=root/f.relative_to(src)
            if f.is_dir():dest.mkdir(exist_ok=True,parents=True)
            elif f==config:dest.write_bytes(data)
            elif f==game or f.suffix in ('.txt','.set'):shutil.copy2(f,dest)
            else:dest.symlink_to(f)
        assert hashlib.sha256((root/game.name).read_bytes()).digest()==hashlib.sha256(game.read_bytes()).digest()
        print('Disposable menu selection',scene,lobby,flush=True)
        try:yield root/game.name,lobby
        finally:assert hashlib.sha256(config.read_bytes()).hexdigest()=='c7de5a293ffeab947502e3a90444ad904d5460a00af8bcfe1ceacaa559a44aa5'
