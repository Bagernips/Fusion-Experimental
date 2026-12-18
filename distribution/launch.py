"""Windows portable Fusion launcher. Persistent files stay beside the extracted app."""
import argparse,msvcrt,winreg,uuid
from contextlib import contextmanager
from startup import ROOT,TITLE,EXE,require,say,sha,frames,precompile
from pathlib import Path
import hashlib,json,os,re,shutil,subprocess,sys
PROFILE='57741c41abc2079d96c254f9d6905a0cda0ee18c347ee50505b3e8f8d87240bd'
GAME='2feb5b0abbb5b48f2d651f2cf03eb84903e8e75524085dadc2de202668f2171d'
CSV='Fusion-predictions.csv'
LIVE=TITLE+'.live'
PRED=TITLE+'.predict.journal'
EARLY=TITLE+'.early.journal'
BIN=TITLE+'.bin'
PRIOR='Fusion-prior.journal'
JOURNAL=TITLE+'.journal'
RECEIPT='verified.json'
def read(path):return json.loads(path.read_bytes())
def atomic(path,obj):
    temp=path.with_name(uuid.uuid4().hex+'.tmp')
    temp.write_bytes(json.dumps(obj,indent=1).encode())
    temp.replace(path)
def check_files():
    p=ROOT/'profile.json'
    require(sha(p)==PROFILE,'Profile changed')
    cfg=read(p)
    for name,digest in cfg['files'].items():
        require(sha(ROOT/name)==digest,'Release mismatch in '+name)
    return cfg
def gpu():
    rows=[]
    key=r'SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}'
    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE,key) as parent:
        for i in range(winreg.QueryInfoKey(parent)[0]):
            name=winreg.EnumKey(parent,i)
            if not name.isdigit():continue
            with winreg.OpenKey(parent,name) as k:
                try:rows.append([str(winreg.QueryValueEx(k,n)[0]).lower() for n in ['MatchingDeviceId','DriverVersion']])
                except FileNotFoundError:continue
    require(rows,'No display driver identity available')
    return sorted(rows)
def context(game):
    require(game.is_file() and sha(game)==GAME,'This release requires the tested PPSA03671 executable revision.')
    return dict(game=GAME,profile=PROFILE,exe=EXE,stamp=(ROOT/'Fusion.exe').stat().st_mtime_ns,
                drivers=gpu(),version=2)
def settings(cfg,game):
    env={k:v for k,v in os.environ.items() if not k.upper().startswith(('KYTY_','FUSION_','APS5_','TRIAL_','ASTROHYBRID_','VK_'))}
    env.update(cfg['flags'])
    return env,['--game',str(game),*cfg['args']]
def safe(path):
    if os.path.lexists(path):
        require(not path.lstat().st_file_attributes & 1024,'Refusing redirected path '+path.name)
        if path.is_file():require(path.stat().st_nlink==1,'Refusing shared writable cache')
@contextmanager
def exclusive():
    lock=ROOT/'launcher.lock'
    safe(lock)
    with lock.open('a+b') as h:
        h.seek(0)
        try:msvcrt.locking(h.fileno(),msvcrt.LK_NBLCK,1)
        except OSError:raise RuntimeError('Fusion is already running here')
        yield
def inventory(cache):
    safe(cache)
    files={}
    for p in cache.iterdir():
        safe(p)
        require(p.is_file(),'Unexpected cache directory')
        if p.name!=RECEIPT:files[p.name]=sha(p)
    return files
def admit(cache,ident,mode):
    files=inventory(cache)
    if mode!='learning':
        require(BIN in files and JOURNAL in files,'Incomplete prepared cache')
    if BIN in files:
        with (cache/BIN).open('rb') as f:
            require(re.fullmatch(rb'KytyPC2:[0-9a-fA-F:]{59}\r?\n',f.readline(160)),'Bad pipeline header')
    for k in (JOURNAL,PRIOR,EARLY,PRED):
        if k in files:
            require((cache/k).stat().st_size>=32,'Empty journal header')
            for tag,_,_ in frames((cache/k).read_bytes()):
                if k==EARLY:require(tag in (b'STGE',b'STGC'),'Non-stage in early journal')
    atomic(cache/RECEIPT,dict(identity=ident,mode=mode,files=files,local=True))
def verify(cache,ident):
    safe(cache);safe(cache/RECEIPT)
    m=read(cache/RECEIPT)
    require(m.get('local') and m['identity']==ident,'Different build, game or driver. Use Rebuild Cache in this installation only.')
    require(inventory(cache)==m['files'],'Cache contents changed. Choose Rebuild Cache.')
    return m
@contextmanager
def fresh(cache):
    safe(cache)
    backup=ROOT/('previous-'+uuid.uuid4().hex)
    if cache.exists():
        cache.rename(backup)
        say('Previous cache retained in '+backup.name)
    try:
        cache.mkdir()
        yield backup
    except BaseException:
        if cache.exists():cache.rename(ROOT/('incomplete-'+uuid.uuid4().hex))
        if backup.exists():backup.rename(cache)
        raise

def prepare(cache,ident,env,args,source=None,rebuild=False):
    require(shutil.disk_usage(ROOT).free>6*2**30,'Need 6 GiB free')
    keep=[]
    if cache.exists():
        safe(cache);safe(cache/RECEIPT)
        require((cache/RECEIPT).is_file(),'Unmanaged cache. Extract to a fresh folder.')
        m=read(cache/RECEIPT)
        require(m.get('local') and m.get('identity',{}).get('version')==2,'Protected or unmanaged cache. Extract to a fresh folder.')
        if m['identity']==ident:
            for k in (PRED,LIVE,JOURNAL,TITLE+'.stages',CSV,EARLY):
                f=cache/k
                safe(f)
                if f.is_file() and sha(f)==m['files'].get(k):keep.append(k)
            if not rebuild:
                verify(cache,ident)
                if not source and m['mode']=='prepared' and m['files'].get(PRED,m['files'][JOURNAL])==m['files'][JOURNAL]:
                    say('Local preparation already verified.')
                    return m
    if source:
        source=source.resolve()
        require(not source.is_relative_to(cache.resolve()) and source.is_file() and 32<source.stat().st_size<=144*2**20,'Choose your own compatible recording outside the cache.')
        require(PRED not in keep and JOURNAL not in keep,'An existing recording is present. Use a fresh installation for another recording.')
        records=source.read_bytes()
        require(records[4:12]==b'KYPJRNL1' and sum(1 for t,_,_ in frames(records) if t==b'PIPE' or t.startswith(b'STG'))>0,'Invalid recording')
    elif PRED not in keep and JOURNAL not in keep:
        if rebuild and cache.exists():
            with fresh(cache):admit(cache,ident,'learning')
            say('Old cache backed up. No compatible journal. Quick Launch will learn locally.')
            return None
        say('No local records yet. Choose Quick Launch, play and exit normally, then use First-Time Setup.')
        return None
    with fresh(cache) as old:
        for k in keep:shutil.copyfile(old/k,cache/k)
        if source:shutil.copyfile(source,cache/PRED)
        if (cache/PRED).is_file():shutil.copyfile(cache/PRED,cache/JOURNAL)
        before=sha(cache/JOURNAL)
        safe(ROOT/'preparation.log')
        precompile(ROOT,env,args,ROOT/'preparation.log')
        require(sha(cache/JOURNAL)==before,'Preparation changed the journal.')
        admit(cache,ident,'prepared')
    return verify(cache,ident)

def update_targets(cache):
    import csv
    log=ROOT/'graphics-use.csv'
    safe(log)
    if not log.is_file():return
    pairs={}
    with log.open(encoding='ascii') as f:
        for row in csv.DictReader(f):
            a,b=row['shader_hash'],row['key']
            if all(re.fullmatch('[0-9a-f]{16}',v) and int(v,16) for v in (a,b)):
                pairs.setdefault((a,b),None)
            if len(pairs)>=256:break
    p=cache/CSV
    if p.exists():
        with p.open(encoding='ascii') as f:
            for r in csv.DictReader(f):
                if len(pairs)>=256:break
                pairs.setdefault((r['shader_hash'],r['pipeline_key']),None)
    if pairs:
        tmp=cache/(uuid.uuid4().hex+'.tmp')
        tmp.write_bytes(('shader_hash,pipeline_key\n'+''.join(a+','+b+'\n' for a,b in pairs)).encode('ascii'))
        tmp.replace(p)
        say(f'Local prediction list saved with {len(pairs)} pairs.')

def play(cache,m,ident,env,args):
    require(shutil.disk_usage(ROOT).free>4*2**30,'Need 4 GiB free for gameplay and cache updates')
    say('Fusion 4K  /  2x FG  /  Validating local shaders')
    if not (cache/EARLY).is_file():env=dict(env,FUSION_EARLY_STAGES='0')
    safe(ROOT/'graphics-use.csv')
    combined=m['mode']=='combined'
    if combined:
        from localprep import combined as full_environment
        env=full_environment(env)
        from coverage_local import Warm
        from localprep import hash_function, W
        import csv
        journal_length=(cache/JOURNAL).stat().st_size
        warm_before=Warm((cache/W).read_bytes(),hash_function(),cache/BIN)
        events=ROOT/'pipeline-events.csv'
        safe(events)
        previous_event_stamp=events.stat().st_mtime_ns if events.exists() else None
        say('Using the verified compute and graphics journal.')
    total=0
    if (cache/EARLY).exists():total=sum(1 for _ in frames((cache/EARLY).read_bytes()))
    retained={k:(cache/k).stat().st_size for k in (LIVE,PRED) if k in m['files']}
    count=ready=0;bad=False;target=False;seen=False
    log=ROOT/'latest.log';safe(log)
    with log.open('w',encoding='utf8') as f:
        proc=subprocess.Popen([str(ROOT/'Fusion.exe'),*args],cwd=ROOT,env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            for raw in proc.stdout:
                line=raw.decode('utf8','replace').rstrip()
                if line.startswith('[reuse-live]') and 'candidates=' in line:
                    total=int(line.split('candidates=')[1].split()[0])
                if line.startswith('[early-stage]'):
                    count+=1;ready+=line.endswith('ready=1')
                    if count%100==0 or count==total:say(f'Early stages checked {count}/{total} | ready {ready}')
                if line.startswith(('[fusion-predict]','[fusion-prior]','[fusion-live]','[reuse-live]','[early]','SHADER_PRECOMPILE','Vulkan pipeline cache:','[ultra]')):
                    if not line.startswith('[ultra]') or not seen or 'midpoints=' in line:say(line)
                    if line.startswith('[ultra]'):seen=True
                    f.write(line+'\n');f.flush()
                if line.startswith('[fusion-predict] targets=') or (combined and line.startswith('[fusion-live] records=')):target=True
                if any(x in line for x in ('[fusion-predict] refusing','[fusion-predict] cannot','[fusion-predict] skipping','[early] invalid','[early] mismatch','FATAL:','VK_ERROR_','DEVICE_LOST','[fusion-miss]')) or (line.startswith('[fusion-live]') and re.search(r'(drops|rejected)=[1-9]',line)):
                    bad=True;f.write(line+'\n')
            rc=proc.wait()
        finally:
            if proc.poll() is None:
                say('Waiting for Fusion to close safely.')
                for _ in proc.stdout:pass
                proc.wait()
    require(rc==0 and not bad and target,'Session unverified. Inspect latest.log before rebuilding.')
    if combined:
        require(all((cache/k).is_file() for k in (JOURNAL,LIVE,BIN,TITLE+'.warm')),'Incomplete cache after play')
        with (cache/JOURNAL).open('rb') as stream:
            require(hashlib.sha256(stream.read(journal_length)).hexdigest()==m['files'][JOURNAL],'Lost journal prefix')
        admit(cache,ident,'combined')
        if events.is_file() and events.stat().st_mtime_ns!=previous_event_stamp:
            with events.open() as trace:usage=warm_before.usage(list(csv.DictReader(trace)))
            for kind,v in usage.items():
                say(f"Local warm coverage | {kind} {v['warm']}/{v['unique']} distinct keyed requests | unkeyed creates {v['unkeyed_creates']}")
            atomic(ROOT/'last-coverage.json',usage)
            if not env.get('KYTY_FUSION_PAD_REPLAY') and not (ROOT/'first-controller-coverage.json').exists():
                final=Warm((cache/W).read_bytes(),hash_function(),cache/BIN)
                report=dict(mode='Live controls. No replay configured.',pipeline_requests=usage,
                    warm_at_launch=len(warm_before.keys),newly_persisted=len(final.keys-warm_before.keys),
                    retained=len(warm_before.keys & final.keys),warm_at_exit=len(final.keys))
                atomic(ROOT/'first-controller-coverage.json',report)
                say(f"New persistent pipelines {report['newly_persisted']} | warm at exit {report['warm_at_exit']}")
        say('Combined journal and driver cache saved.')
        return
    for k,digest in m['files'].items():
        if k in (PRIOR,EARLY,CSV,JOURNAL):require(sha(cache/k)==digest,'Read-only local record changed')
    for k in (PRED,LIVE):
        require((cache/k).is_file(),'Missing recorded file '+k)
        if k in retained:
            digest=hashlib.sha256()
            with (cache/k).open('rb') as f:
                left=retained[k]
                while left:
                    chunk=f.read(min(left,2**20))
                    require(chunk,'Lost learned records in '+k)
                    digest.update(chunk);left-=len(chunk)
            require(digest.hexdigest()==m['files'][k],'Learned data was rewritten. Review '+k)
    update_targets(cache)
    admit(cache,ident,m['mode'])
    say('Session complete. Local cache recorded for Quick Launch.')
def pick(title,pattern):
    from tkinter import Tk,filedialog
    root=Tk();root.withdraw()
    try:return filedialog.askopenfilename(title=title,filetypes=[('Fusion',pattern)],parent=root)
    finally:root.destroy()
def check_runtime():
    import ctypes
    import tkinter
    import calibrate, coverage_local, graphics_setup, localprep, menu_setup, opening, scene
    require(__debug__ and sys.maxsize > 2**32, 'Use 64-bit Python with assertions enabled.')
    require(sha(ROOT/'Fusion.exe') == EXE, 'Startup executable pin mismatch')
    require(localprep.hash_function()(b'') == 0x2d06800538d394c2, 'Checksum self-test failed')
    for style in ('Regular','Bold','Italic','BoldItalic'):
        font=ROOT/'assets'/'fonts'/('NotoSans-'+style+'.ttf')
        require(font.is_file() and font.stat().st_size > 0, 'Missing font '+font.name)
    # Load the system Vulkan runtime, independent of the SDK and PATH.
    ctypes.WinDLL('vulkan-1.dll', winmode=0x800).vkCreateInstance
    t=tkinter.Tk()
    try:
        t.withdraw()
        require(t.tk.call('info','patchlevel'), 'Tk unavailable')
    finally:
        t.destroy()
    result=subprocess.run([str(ROOT/'Fusion.exe'),'--help'],cwd=ROOT,
                          stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=30)
    require(result.returncode == 0 and b'--game' in result.stdout,
            'Fusion.exe startup failed (code %s). Check the Visual C++ x64 runtime.' % result.returncode)
    say('Installation check passed. Game setup and rendering have not been tested.')

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('game',nargs='?')
    parser.add_argument('--mode',choices=['quick','setup','rebuild'])
    parser.add_argument('--journal',type=Path)
    parser.set_defaults(route=None)
    parser.add_argument('--saves',type=Path,help='Use a disposable copy of local profiles for automatic setup')

    parser.add_argument('--check',action='store_true')
    parser.add_argument('--prepare-only',action='store_true')
    parser.add_argument('--verify',action='store_true')
    opt=parser.parse_args()
    cfg=check_files()
    say('Fusion   |   936p to 4K   |   2x frame generation   |   Local learning')
    if opt.check:return check_runtime()
    with exclusive():
        cache=ROOT/'_PipelineCache';saved=ROOT/'game.txt';safe(saved)
        mode=opt.mode
        if not mode and not opt.verify:
            say('1  Quick Launch\n2  First-Time Setup\n3  Rebuild Cache')
            mode={'1':'quick','2':'setup','3':'rebuild'}.get(input('Choose 1, 2 or 3  ').strip())
            if not mode:return
        path=opt.game or (saved.read_text(encoding='utf8') if saved.is_file() else '')
        if not path or not Path(path).exists():path=pick('Fusion - select your own game executable','eboot.bin')
        if not path:return
        game=Path(path).resolve()
        if game.is_dir():game=game/'eboot.bin'
        ident=context(game);env,args=settings(cfg,game)
        say('Verifying local cache integrity...')
        if opt.verify:
            m=verify(cache,ident);say(f"Verified {len(m['files'])} files | {m['mode']}")
            return
        if mode=='quick':
            require(not opt.journal and not opt.prepare_only,'Choose setup to prepare a recording.')
            if not cache.exists():
                say('No verified local cache. Running First-Time Setup.')
                import localprep
                m=localprep.setup(sys.modules[__name__],cache,ident,env,args,opt,False)
            else:
                m=verify(cache,ident)
        else:
            if opt.journal:
                require(not (cache/'local-plan.json').exists(),'Keep combined learning in this installation.')
                m=prepare(cache,ident,env,args,opt.journal,mode=='rebuild')
            else:
                import localprep
                m=localprep.setup(sys.modules[__name__],cache,ident,env,args,opt,mode=='rebuild')
            if not m:return
        saved.write_text(str(game),encoding='utf8')
        if m['mode']=='combined' and mode in ('setup','rebuild','quick'):
            from menu_setup import menu_pass
            import tempfile
            if 'CABIN' not in read(cache/'local-plan.json').get('menus',{}):
                with tempfile.TemporaryDirectory(prefix='menu-pass-',dir=ROOT) as temp:
                    m=menu_pass(sys.modules[__name__],cache,ident,env,args,Path(temp)/'capture',saves=opt.saves or ROOT/'_SaveData')
        if not opt.prepare_only:
            if m['mode']=='combined':
                from scene import locked
                with locked(game,'FARM',ROOT) as (exe,_):
                    play(cache,m,ident,env,[args[0],str(exe),*args[2:]])
            else:play(cache,m,ident,env,args)
if __name__=='__main__':
    try:main()
    except (Exception,KeyboardInterrupt) as error:
        say('Fusion stopped. '+(str(error) or 'Cancelled.'));sys.exit(1)
