"""Automated opening and graphics coverage. Never seed from an existing shader/cache bank."""
import csv, json, os, shutil, subprocess, time
from pathlib import Path
import calibrate, opening
from startup import require, sha, say, TITLE, ROOT, frames

def keys(cache):
    from localprep import J, hash_function
    h=hash_function()
    return {h(p) or 1 for tag,p,_ in frames((cache/J).read_bytes()) if tag==b'PIPE'}

def write(path,obj):
    path.with_suffix('.new').write_text(json.dumps(obj,indent=1))
    path.with_suffix('.new').replace(path)

def first(work,env,args,saves,extra=()):
    if saves:
        import launch
        launch.safe(saves)
        require(not ROOT.is_relative_to(saves.resolve()),'Invalid local profile')
        for p in saves.rglob('*'):launch.safe(p)
    slot=opening.free_slot(saves)
    route=work.parent/'automatic.pad'
    opening.schedule(route,slot)
    say(f'1/3  Discovering the opening in disposable slot {slot}. No progress will be committed to your saves.')
    try:
        calibrate.collect(work,env,args,(route,saves),7000,extra,slot)
    except ValueError:
        # Retry only a fully closed local run that reached the intro but missed
        # the interaction. A close, cancellation, failed process or invalid profile
        # must never restart the game.
        result=work/'result.json'
        if not result.is_file():raise
        prev=json.loads(result.read_bytes())
        if not (prev['reason']=='target' and prev['exit']==0 and prev.get('intro')
                and not prev.get('combat') and not (ROOT/'preparation.stop').exists()):raise
        prior=work.with_name('initial-opening')
        require(work.resolve().parent==prior.resolve().parent and not prior.exists(),'Unsafe temporary workspace')
        work.rename(prior)
        route=work.parent/'shifted.pad'
        opening.schedule(route,slot,start=450)
        say('Opening interaction missed. Retiming once with the same local driver cache.')
        status=calibrate.collect(work,env,args,(route,saves),7000,extra,slot,prior)
        shutil.copyfile(prior/'session/pipeline-events.csv',work/'initial-events.csv')
        status['first_discovery_seconds']=prev['elapsed']
        status['elapsed']+=prev['elapsed']
        write(work/'result.json',status)
    return slot

def expand(work,env,args,extra=()):
    from localprep import J,L,W,B,combined
    status=json.loads((work/'result.json').read_bytes())
    require(status['reason']=='target' and status['exit']==0 and status.get('intro') and status.get('combat') and 0<status['intro']<status['combat']<=status['frames']-1000,'Incomplete New Game discovery')
    require('graphics_pass' not in status,'Graphics pass already complete')
    start=time.monotonic()
    slot=status['slot']
    src=work/'session';anchor=work/'anchor'
    require((anchor/TITLE/f'i38-slot{slot}-game-autosave'/'game.save').is_file(),'Missing local opening checkpoint')
    d=work/'alternate';d.mkdir()
    for name in ('Fusion.exe','libwinpthread-1.dll','quality936.json'):
        shutil.copy2(src/name,d/name)
        require(sha(d/name)==sha(ROOT/name),'Runtime changed')
    shutil.copytree(src/'assets',d/'assets')
    shutil.copytree(anchor,d/'_SaveData')
    base=src/'_PipelineCache';cache=d/'_PipelineCache'
    cache.mkdir()
    for name in (J,L,W,B):shutil.copy2(base/name,cache/name)
    before=keys(base)
    route=work/'alternate.pad'
    opening.schedule(route,slot,length=2100,alternate=True)
    flags=dict(combined(env),KYTY_FUSION_PAD_REPLAY=str(route.resolve()),KYTY_NEXT11_TRACE='1',SDL_AUDIO_DRIVER='dummy')
    stop=ROOT/'preparation.stop'
    require(not any(f.exists() for f in (stop,*extra)),'Cancelled')
    say(f'2/3  Resolving additional camera and menu states | {len(before)} exact graphics pipelines already recorded')
    with (work/'alternate.log').open('wb') as out:
        proc=subprocess.Popen([str(d/'Fusion.exe'),*args],cwd=d,env=flags,stdin=subprocess.DEVNULL,stdout=out,stderr=subprocess.STDOUT,creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            result=calibrate.watch(proc,d,1500,stop,extra)
        finally:
            if proc.poll() is None:
                h=calibrate.window(proc.pid)[0]
                if h:calibrate.c.windll.user32.PostMessageW(h,16,0,0)
                proc.wait()
    require(result['reason']=='target' and result['exit']==0,'Incomplete graphics pass')
    log=(work/'alternate.log').read_text(errors='replace')
    require('3840x2160' in log and '[ultra] 4K temporal pipeline ready' in log and not any(x in log for x in ('VK_ERROR_','DEVICE_LOST','FATAL:','[fusion-miss]')),'Graphics pass unverified')
    after=keys(cache)
    require(before<=after and (cache/J).read_bytes().startswith((base/J).read_bytes()),'Earlier recording was lost')
    with (work/'combined-events.csv').open('w',newline='') as dst:
        writer=None
        for path in (src,d):
            with (path/'pipeline-events.csv').open() as f:
                rows=csv.DictReader(f)
                if writer is None:
                    writer=csv.DictWriter(dst,fieldnames=rows.fieldnames)
                    writer.writeheader()
                writer.writerows(rows)
    result.update(graphics_before=len(before),graphics_added=len(after-before),graphics_after=len(after))
    status['graphics_pass']=result
    status['elapsed']=round(status['elapsed']+time.monotonic()-start,3)
    write(work/'result.json',status)
    say(f'Added {len(after-before)} distinct graphics states. Earlier states retained.')
    return status

