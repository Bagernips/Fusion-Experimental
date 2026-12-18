"""Private, local calibration using Fusion's normal combined recording path."""
import ctypes as c, hashlib, json, mmap, os, shutil, struct, subprocess, time
from ctypes import wintypes as wt
from pathlib import Path
from startup import ROOT,TITLE,sha,require,say
def index(game,stop):
    sizes={}
    start=time.monotonic()
    files=[game]+[p for name in ('material','materialgraph') for p in game.parent.rglob(name)
                  if p.is_file() and p.resolve().is_relative_to(game.parent)]
    for i,p in enumerate(files):
        require(not stop.exists(),'Cancelled')
        if not p.stat().st_size:continue
        with p.open('rb') as f,mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ) as buf:
            at=-1
            while True:
                at=buf.find(b'barefoot',at+1)
                if at<0 or at+48>len(buf):break
                v,n,l,m=struct.unpack_from('<4I',buf,at+16)
                length=((n+15)&~15)+l
                off=at-((length+15)&~15)-((m+15)&~15)
                if v!=1 or not n or length%4 or m>1<<20 or off<0 or length>64<<20:continue
                sizes[hashlib.blake2b(buf[off:off+length],digest_size=16).hexdigest()]=length
        say(f'Indexing {i+1}/{len(files)} | {len(sizes)} distinct local programs')
    require(sizes,'No indexable program data')
    return sizes,round(time.monotonic()-start,3)
def window(pid):
    u=c.windll.user32
    u.IsWindowVisible.argtypes=[wt.HWND]
    u.GetWindowThreadProcessId.argtypes=[wt.HWND,c.POINTER(wt.DWORD)]
    u.GetClientRect.argtypes=[wt.HWND,c.POINTER(wt.RECT)]
    u.GetForegroundWindow.restype=wt.HWND
    u.PostMessageW.argtypes=[wt.HWND,wt.UINT,wt.WPARAM,wt.LPARAM]
    found=[]
    @c.WINFUNCTYPE(wt.BOOL,wt.HWND,wt.LPARAM)
    def cb(h,_):
        v=wt.DWORD()
        u.GetWindowThreadProcessId(h,c.byref(v))
        if v.value==pid and u.IsWindowVisible(h):
            r=wt.RECT()
            u.GetClientRect(h,c.byref(r))
            if r.right>800:found.append((h,r.right,r.bottom,u.GetForegroundWindow()==h))
        return True
    u.EnumWindows(cb,0)
    return found[0] if found else (0,0,0,False)
def watch(proc,folder,goal,stop,extra=(),journey=None):
    start=last=time.monotonic();prev=n=visible=samples=focused=0
    reason='closed'
    native=folder/'native-frames.csv'
    while proc.poll() is None:
        now=time.monotonic()
        if native.is_file():n=max(0,native.read_bytes().count(b'\n')-1)
        if journey:
            journey.poll(n)
            if journey.anchor:goal=journey.anchor+journey.span
        hwnd,w,h,active=window(proc.pid)
        if n>=700:
            samples+=1;visible+=(w,h)==(3840,2160);focused+=active
        if n-prev>=100 or now-last>=15:
            j=folder/'_PipelineCache'/(TITLE+'.journal')
            say(f'Route {n}/{goal} native frames | {now-start:.0f}s | journal {(j.stat().st_size if j.exists() else 0)/1048576:.1f} MiB')
            prev=n;last=now
        cancel=(journey and journey.abort) or any(f.exists() for f in (stop,*extra)) or shutil.disk_usage(folder).free<3*2**30 or now-start>3600
        if hwnd and (cancel or n>=goal):
            reason='cancelled' if cancel else 'target'
            c.windll.user32.PostMessageW(hwnd,16,0,0)
            break
        time.sleep(.35)
    return dict(exit=proc.wait(),frames=n,reason=reason,samples=samples,visible=visible,focused=focused,seconds=round(time.monotonic()-start,3))
def collect(work,env,args,fixture,goal,extra=(),slot=None,continuation=None):
    start=time.monotonic()
    stop=ROOT/'preparation.stop'
    game=Path(args[1])
    work.mkdir()
    sizes,seconds=index(game,stop)
    (work/'index.json').write_text(json.dumps(sizes))
    app=work/'session';app.mkdir()
    for name in ('Fusion.exe','libwinpthread-1.dll','quality936.json','assets'):
        src=ROOT/name
        if src.is_dir():shutil.copytree(src,app/name)
        else:shutil.copy2(src,app/name)
    require(not (app/'hints').exists() and not list(app.rglob('*.kyhints')),'Unexpected hints')
    if fixture:
        route,saves=fixture
        if saves:shutil.copytree(saves,app/'_SaveData')
        env=dict(env,KYTY_FUSION_PAD_REPLAY=str(route.resolve()))
    env=dict(env,FUSION_PREDICT_GRAPHICS='0',FUSION_PREDICT_LEARN='0',FUSION_EARLY_STAGES='0',
             KYTY_PRECOMPILE='1',KYTY_PRECOMPILE_PAIR='0',KYTY_PRECOMPILE_PREDICT='0',
             KYTY_NEXT11_TRACE='1',SDL_AUDIO_DRIVER='dummy')
    if continuation:
        from localprep import combined,J,L,W,B
        env=combined(env)
        cache=app/'_PipelineCache';cache.mkdir()
        for name in (J,L,W,B):shutil.copy2(continuation/'session/_PipelineCache'/name,cache/name)
    from opening import Journey
    journey=Journey(app,slot) if slot else None
    say('Resolving local dispatches and draws in a disposable session. Close the game to cancel.')
    with (work/'calibration.log').open('wb') as out:
        proc=subprocess.Popen([str(app/'Fusion.exe'),*args],cwd=app,env=env,stdin=subprocess.DEVNULL,
                              stdout=out,stderr=subprocess.STDOUT,creationflags=subprocess.CREATE_NO_WINDOW)
        try:status=watch(proc,app,goal,stop,extra,journey)
        finally:
            if proc.poll() is None:
                h=window(proc.pid)[0]
                if h:c.windll.user32.PostMessageW(h,16,0,0)
                proc.wait()
    if journey:
        status.update(slot=slot,intro=journey.begin,combat=journey.anchor)
    status.update(indexed=len(sizes),index_seconds=seconds,elapsed=round(time.monotonic()-start,3),goal=goal)
    (work/'result.json').write_text(json.dumps(status,indent=1))
    require(status['reason']=='target' and status['exit']==0,'Incomplete calibration. Original cache retained.')
    if journey:journey.validate(status['frames'])
    say(str(status))
    return status
