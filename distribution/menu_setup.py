"""Bounded supplemental graphics and compute discovery in the local opening menu."""
from pathlib import Path
import json,sys,time,shutil,subprocess,csv
from startup import TITLE,ROOT,require,sha,say,precompile,frames
from coverage_local import Warm
from localprep import combined,hash_function,J,B,L,W,S,PLAN
from graphics_setup import keys
from scene import locked
import opening,calibrate
def menu_pass(la,cache,ident,env,args,work,*,scene='CABIN',stops=(),saves=None):
    begin=time.monotonic()
    m=la.verify(cache,ident)
    require(m['mode']=='combined','Exact records required')
    plan=la.read(cache/PLAN)
    if scene in plan.get('menus',{}):return m
    require(not (ROOT/'preparation.stop').exists(),'Cancelled')
    work.mkdir()
    d=work/'menu';d.mkdir()
    for p in ('Fusion.exe','libwinpthread-1.dll','quality936.json'):shutil.copy2(ROOT/p,d/p)
    shutil.copytree(ROOT/'assets',d/'assets')
    if saves and saves.is_dir():
        for p in saves.rglob('*'):la.safe(p)
        shutil.copytree(saves,d/'_SaveData')
    src=d/'_PipelineCache';src.mkdir()
    for p in (J,B,L,W,S):
        if (cache/p).exists():shutil.copy2(cache/p,src/p)
    old=Warm((cache/W).read_bytes(),hash_function(),cache/B)
    before=keys(cache)
    # Never navigate or select a save. All controls are neutral past the stop threshold.
    route=work/'neutral.pad';opening.schedule(route,1,start=850,length=1300)
    env=dict(combined(env),KYTY_FUSION_PAD_REPLAY=str(route.resolve()),KYTY_NEXT11_TRACE='1',SDL_AUDIO_DRIVER='dummy')
    say('Additional local menu discovery | '+scene)
    with locked(Path(args[1]),scene,work) as (exe,expected), (work/'menu.log').open('wb') as log:
        cmd=[str(d/'Fusion.exe'),args[0],str(exe),*args[2:]]
        proc=subprocess.Popen(cmd,cwd=d,env=env,stdin=subprocess.DEVNULL,stdout=log,stderr=subprocess.STDOUT,creationflags=subprocess.CREATE_NO_WINDOW)
        try:result=calibrate.watch(proc,d,330,ROOT/'preparation.stop',stops)
        finally:
            if proc.poll() is None:
                h=calibrate.window(proc.pid)[0]
                if h:calibrate.c.windll.user32.PostMessageW(h,16,0,0)
                proc.wait()
    require(result['exit']==0 and result['reason']=='target','Menu capture cancelled or failed')
    prefs=d/'_SaveData'/TITLE/'i38-null-prefs/prefs.save'
    require(prefs.is_file() and expected.encode() in prefs.read_bytes(),'Menu scene unverified')
    after=keys(src)
    require(before<=after and (src/J).read_bytes().startswith((cache/J).read_bytes()),'Lost earlier records')
    with (d/'pipeline-events.csv').open() as f:events=list(csv.DictReader(f))
    coverage=old.usage(events)
    recorded=Warm((src/W).read_bytes(),hash_function(),src/B)
    require(old.keys<=recorded.keys,'Lost old warm entries')
    for kind in ('compute','graphics'):
        current={int(x['key'],16) for x in events if x['event']=='precompile_'+kind}
        require(current and all(recorded.contains(k,kind=='graphics') for k in current),'Incomplete menu coverage')
    # This only checks the new files. It cannot see any player save or existing training bank.
    check=precompile(d,env,args,work/'checked.log')
    require(check['total']=='0' and check['compiled']=='0','Unexpected cold work after menu discovery')
    result.update(graphics_added=len(after-before),usage=coverage,extra_warm=len(recorded.keys-old.keys),
                  elapsed=round(time.monotonic()-begin,3))
    la.atomic(work/'menu-result.json',result)
    say(str(result))
    plan.setdefault('menus',{})[scene]=result
    plan['setup_seconds']=round(plan['setup_seconds']+result['elapsed'],3)
    plan['total_warm']=len(recorded.keys)
    plan['all_graphics']=len(after)
    plan['all_compute']=sum(t in (b'STGE',b'STGC') and int.from_bytes(p[:4],'little')==4 for t,p,r in frames((src/J).read_bytes()))
    with la.fresh(cache):
        for name in (J,B,L,W,S):
            if (src/name).is_file():shutil.copy2(src/name,cache/name)
        la.atomic(cache/PLAN,plan)
        la.admit(cache,ident,'combined')
        return la.verify(cache,ident)
