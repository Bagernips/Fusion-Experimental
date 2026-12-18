"""Local-only dual pipeline preparation. Never import a prebuilt game cache."""
import csv,ctypes as c,hashlib,json,os,re,shutil,struct,time,uuid
from collections import Counter,defaultdict
from pathlib import Path
from startup import ROOT,TITLE,require,sha,say,frames,precompile
from calibrate import collect

J=TITLE+'.journal'
B=TITLE+'.bin'
W=TITLE+'.warm'
L=TITLE+'.live'
S=TITLE+'.stages'
PLAN='local-plan.json'
def hash_function():
    path=ROOT/'FusionStageChecksum.dll'
    require(sha(path)=='fe2873072444c974faeac976d8dbd99ab8c077074f8a3bec1fcbd74bb71c80d0','Checksum helper changed')
    fn=c.CDLL(str(path)).XXH3_64bits
    fn.argtypes=(c.c_void_p,c.c_size_t)
    fn.restype=c.c_uint64
    return lambda data:fn(data,len(data))

def combined(env):
    # Use the native full journal path. The graphics-only selector omits dispatches.
    # Do not re-create already warm handles on background workers.
    return dict(env,FUSION_PREDICT_GRAPHICS='0',FUSION_PREDICT_LEARN='0',
                KYTY_PRECOMPILE='1',KYTY_PRECOMPILE_PAIR='0',KYTY_PRECOMPILE_PREDICT='0',
                KYTY_PRECOMPILE_REUSE='0',FUSION_EARLY_STAGES='0')

def rank(source,trace,index):
    require(32<source.stat().st_size<=256*2**20,'Missing or oversized local journal')
    data=source.read_bytes()
    require(data[4:12]==b'KYPJRNL1','Journal header changed')
    digest=hash_function()
    cost=defaultdict(int);keycost=defaultdict(int);shaders={}
    if trace and trace.exists():
        with trace.open() as f:
            for row in csv.DictReader(f):
                e=row['event'];h=int(row['shader_hash'],16);k=int(row['key'],16)
                duration=int(row['end_ns'])-int(row['start_ns'])
                if h and e in ('stage_miss','ahead_graphics','ahead_compute'):
                    cost[h]=max(cost[h],duration)
                if e in ('create_graphics','create_compute') and k:
                    shaders[k]=h
                    keycost[k]=max(keycost[k],duration)
                    if h:cost[h]=max(cost[h],duration)
    groups=[[],[],[],[]]; seen=set(); counts=Counter()
    for tag,p,raw in frames(data):
        require(digest(raw[4:-8])==struct.unpack_from('<Q',raw,len(raw)-8)[0],'Damaged local journal frame')
        if raw in seen:
            counts['duplicates']+=1
            continue
        seen.add(raw)
        if tag in (b'STGE',b'STGC'):
            k,h,_,n=struct.unpack_from('<IQII',p)
            require(0<n and 20+4*n<=len(p),'Stage code bounds')
            code=p[20:20+4*n]
            require(digest(code)==h or struct.unpack_from('<I',p,20+4*n)[0]>0,'Unmatched stage hash')
            if index is not None:
                match=index.get(hashlib.blake2b(code,digest_size=16).hexdigest())==len(code)
                counts['indexed' if match else 'runtime_only']+=1
            groups[1 if k==4 else 0].append((cost[h],raw))
            counts['stages']+=1
            if k==4:counts['compute']+=1
        elif tag==b'PIPE':
            key=digest(p) or 1
            groups[2].append((max(keycost[key],cost[shaders.get(key)]),raw))
            counts['graphics']+=1
        else:
            require(tag==b'TMPL','Unexpected journal record')
            groups[3].append((0,raw))
    require(counts['compute'] and counts['graphics'],'Partial recording. Both dispatches and draws are required.')
    for group,name in [(groups[1],'compute'),(groups[2],'graphics')]:
        # Stable first-use order within cost ties, never merge specializations by shader hash.
        group.sort(key=lambda x:-x[0])
        counts[name+'_timed']=sum(score>0 for score,_ in group)
        counts[name+'_max_ms']=round(group[0][0]/1e6,2)
    ranked=data[:32]+b''.join(raw for group in groups for _,raw in group)
    return ranked,dict(counts)

def finish(la,cache,ident,env,args,work,previous=None,*,recheck=False):
    start=time.monotonic()
    if previous is None:
        status=la.read(work/'result.json')
        require(status['exit']==0 and status['reason']=='target','Incomplete route')
        src=work/'session/_PipelineCache'
        index=la.read(work/'index.json')
        trace=work/'session/pipeline-events.csv'
        if status.get('graphics_pass'):
            src=work/'alternate/_PipelineCache'
            trace=work/'combined-events.csv'
        keep=(B,W,L,S)
    else:
        src=previous
        index=None
        status={'elapsed':0}
        trace=ROOT/'pipeline-events.csv'
        keep=tuple(name for name in (L,S) if (src/name).is_file() and sha(src/name)==la.read(src/la.RECEIPT)['files'].get(name))
    # A partially completed pass may provide unique warm keys. Check every pass
    # in the chain when measuring the exact compute inventory.
    if status.get('first_discovery_seconds'):
        require((work/'initial-events.csv').is_file(),'Missing timings from initial discovery')
        with (work/'all-events.csv').open('w',newline='') as out:
            for i,log in enumerate((work/'initial-events.csv',trace)):
                with log.open() as f:
                    if i:next(f)
                    shutil.copyfileobj(f,out)
        trace=work/'all-events.csv'
    ranked,counts=rank(src/J,trace,index)
    say(f"Resolved {counts['compute']} compute and {counts['graphics']} graphics variants | {counts['stages']} local stages")
    for name in keep:
        p=src/name
        la.safe(p)
        if p.is_file():shutil.copy2(p,cache/name)
    (cache/J).write_bytes(ranked)
    before=sha(cache/J)
    log=work/'preparation.log'
    expand=(bool(status.get('graphics_pass')) or previous is not None) and not recheck
    if expand:say('3/3  Checking exact records and preparing graphics specialisations from local state')
    run=precompile(ROOT,combined(env),args,log,graphics_variants=expand)
    require(sha(cache/J)==before,'Native worker changed journal')
    require((cache/W).is_file() and (cache/B).is_file(),'Cache persistence failed')
    done=int(run['total']);warm=int(run['cached'])
    expected=counts['compute']+counts['graphics']
    extra=done+warm-expected
    require(extra==0 or (expand and extra>0),'Incomplete native plan')
    from coverage_local import Warm
    persisted=Warm((cache/W).read_bytes(),hash_function(),cache/B)
    # A predicted pipeline can be remapped onto an existing exact key at
    # the draw's push cursor. Count persisted unique keys, never job attempts.
    require(len(persisted.keys)>=expected,'Incomplete exact driver set')
    extra=len(persisted.keys)-expected
    from graphics_setup import keys
    require(all(persisted.contains(key,True) for key in keys(cache)),'Missing observed graphics key')
    if trace.is_file() and status.get('graphics_pass'):
        with trace.open() as f:
            dispatch={int(r['key'],16) for r in csv.DictReader(f) if r['event']=='create_compute' and int(r['key'],16)}
        require(len(dispatch)==counts['compute'] and all(persisted.contains(k,False) for k in dispatch),'Incomplete compute coverage')
    if expand:say(f'Additional predicted graphics variants {extra}')
    plan=dict(route=status,records=counts,workers=run,checked=expected,predicted_graphics=extra,
              setup_seconds=round(status['elapsed']+time.monotonic()-start,3))
    la.atomic(cache/PLAN,plan)
    la.admit(cache,ident,'combined')
    say(f"Prepared {expected}/{expected} local variants | warm including predictions {warm} | worker jobs {done} | setup {plan['setup_seconds']:.1f}s")
    return la.verify(cache,ident)


def setup(la,cache,ident,env,args,opt,rebuild):
    require(shutil.disk_usage(ROOT).free>7*2**30,'Need at least 7 GiB free')
    require(not (ROOT/'preparation.stop').exists(),'Remove the local preparation.stop flag to proceed')
    retain=False
    if cache.exists():
        la.safe(cache);la.safe(cache/la.RECEIPT)
        receipt=la.read(cache/la.RECEIPT)
        require(receipt.get('local') and receipt.get('identity',{}).get('version')==2,'Unmanaged cache')
        if not rebuild:
            la.verify(cache,ident)
            if receipt['mode']=='combined':
                say('Already prepared. Verified the persistent local compute and graphics cache.')
                return receipt
            if receipt['files']:
                # An existing graphics-only journal stays untouched during collection.
                say('Existing records will remain in a separate backup.')
        if rebuild and receipt['identity']==ident and receipt['mode']=='combined':
            la.safe(cache/J)
            retain=(cache/J).is_file() and sha(cache/J)==receipt['files'].get(J)
    work=ROOT/('local-setup-'+uuid.uuid4().hex)
    if retain:
        work.mkdir()
        with la.fresh(cache) as previous:
            return finish(la,cache,ident,env,args,work,previous)
    # Only the caller's local profile is used. Never take a journal or an earlier combat checkpoint.
    import tempfile,graphics_setup
    require(not opt.route,'Automatic setup generates its own route.')
    local=ROOT/'_SaveData'
    saves=opt.saves.resolve(strict=True) if opt.saves else local if local.is_dir() else None
    with tempfile.TemporaryDirectory(prefix='calibration-',dir=ROOT) as tmp:
        temp=Path(tmp)
        require(temp.resolve().parent==ROOT.resolve(),'Invalid calibration folder')
        work=temp/'capture'
        try:
            from scene import locked
            with locked(Path(args[1]),'FARM',temp) as (exe,_):
                graphics_setup.first(work,env,[args[0],str(exe),*args[2:]],saves)
            graphics_setup.expand(work,env,args)
            with la.fresh(cache):
                return finish(la,cache,ident,env,args,work)
        finally:
            if (work/'preparation.log').is_file():
                la.safe(ROOT/'preparation.log')
                shutil.copyfile(work/'preparation.log',ROOT/'preparation.log')
