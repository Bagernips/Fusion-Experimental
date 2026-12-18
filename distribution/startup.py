"""Fusion local preparation using the existing native compiler."""
import hashlib,os,re,shutil,struct,subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parent
TITLE='PPSA03671'
EXE='6c8225401f00c1dee07fdcd5218d46cdc0b28bd0381205544c0d58a96e59e3f1'
def require(ok,msg):
    if not ok:raise ValueError(msg)
def sha(p):
    with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def say(line):print(line,flush=True)
def frames(data):
    i=32
    while i<len(data):
        require(i+16<=len(data),'Incomplete cache record')
        n=struct.unpack_from('<I',data,i)[0]
        end=i+12+4*n
        require(0<n<=1<<24 and end<=len(data),'Invalid cache record bounds')
        yield data[i+4:i+8],data[i+8:end-8],data[i:end]
        i=end
def precompile(app,env,args,log,*,graphics_variants=False):
    require(shutil.disk_usage(app).free>6*2**30,'Need at least 6 GiB free on the cache drive.')
    env=dict(env,KYTY_PRECOMPILE_PAIR='0',KYTY_PRECOMPILE_PREDICT='1' if graphics_variants else '0')
    opts=['--precompile-only','--precompile-threads',str(min(8,max(1,(os.cpu_count() or 4)//2)))]
    done=start=None
    say('Reading local game files. Preparing shaders and pipelines before play.')
    with log.open('w',encoding='utf8') as f:
        proc=subprocess.Popen([str(app/'Fusion.exe'),*args,*opts],cwd=app,env=env,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,creationflags=subprocess.CREATE_NO_WINDOW)
        def cancel():
            if ((ROOT/'preparation.stop').exists() or log.with_suffix('.stop').exists()) and proc.poll() is None:
                try:proc.stdin.write(b'quit\n');proc.stdin.flush()
                except OSError:pass
        try:
            for raw in proc.stdout:
                s=raw.decode('utf8','replace').strip()
                f.write(s+'\n')
                if 'PRECOMPILE_' in s:
                    f.flush();cancel()
                    if s.startswith('PRECOMPILE_START '):
                        start=dict(re.findall(r'(\w+)=(\S+)',s))
                        say(f"Recorded warm jobs {start['cached']} | jobs queued {start['total']} | skipped suspects {start['suspects']}")
                    elif s.startswith('PRECOMPILE_PROGRESS '):
                        fields=dict(re.findall(r'(\w+)=(\S+)',s))
                        cached=int(start['cached']) if start else 0
                        total=int(fields['total'])+cached
                        if total==0:say('No usable preparation jobs discovered.')
                        else:say(f"Verified or completed {cached+int(fields['done'])}/{total} | warm {cached} | new graphics {fields['graphics']} | new compute {fields['compute']} | {fields['elapsed_s']}s")
                    elif s.startswith('PRECOMPILE_'):say(s)
                    if s.startswith('PRECOMPILE_DONE '):done=dict(re.findall(r'(\w+)=(\S+)',s))
            rc=proc.wait()
        finally:
            if proc.poll() is None:
                try:proc.stdin.write(b'quit\n');proc.stdin.flush()
                except OSError:pass
                for _ in proc.stdout:pass
                proc.wait()
    require(rc==0 and start and done and start['total']==done['total'] and start['suspects']=='0' and done.get('status')=='complete' and done.get('done')==done.get('total'),'Incomplete preparation. Check preparation.log.')
    require(int(done['total'])+int(start['cached'])>0 and done['failed']==done['mismatches']=='0','No usable jobs or preparation failed. Previous cache retained.')
    return {**start,**done}
