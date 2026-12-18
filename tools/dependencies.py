"""Fetch the upstream gitlinks recorded for the Fusion preview."""
import argparse,json,re,subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def run(folder,*args):
    subprocess.run(['git','-C',str(folder),*args],check=True)
def verify(folder,expected):
    def read(*args):
        return subprocess.check_output(['git','-C',str(folder),*args],text=True).strip()
    if not (folder/'.git').exists() or read('rev-parse','HEAD')!=expected or read('status','--porcelain','--untracked-files=no'):
        raise RuntimeError(f'Unexpected or modified dependency at {folder}. Preserve local changes and use a clean tree.')
def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--check',action='store_true',help='Validate without fetching')
    args=parser.parse_args()
    for path,entry in json.loads((ROOT/'dependencies.json').read_text()).items():
        folder=ROOT/path
        url,ref=entry['url'],entry['commit']
        if not (re.fullmatch(r'3rdparty/[A-Za-z0-9_-]+',path) and re.fullmatch(r'https://github.com/[\w.-]+/[\w.-]+\.git',url) and re.fullmatch('[a-f0-9]{40}',ref)):
            raise ValueError(path)
        if not args.check and not (folder/'.git').exists():
            folder.mkdir(exist_ok=True)
            if any(folder.iterdir()):raise RuntimeError(f'Occupied dependency directory {folder}')
            run(folder,'init','-q')
            run(folder,'remote','add','origin',url)
            run(folder,'fetch','--depth=1','origin',ref)
            run(folder,'checkout','--detach',ref)
        verify(folder,ref)
        print(path,ref[:12])
if __name__=='__main__':main()
