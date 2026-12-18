"""Local opening calibration. Use only a disposable copy with a vacant slot."""
import struct,re,time,hashlib,json
from pathlib import Path
from startup import TITLE,require,say

def free_slot(saves):
    for n in (1,2,3):
        if not saves or not list((saves/TITLE).glob(f'*slot{n}-*')):return n
    raise ValueError('No empty profile in calibration copy. Choose a fresh local profile.')

def schedule(path,slot,start=400,length=7400,alternate=False):
    require(slot in (1,2,3),'Invalid slot')
    state=bytearray(120)
    state[4:8]=bytes([128]*4)
    state[76]=state[104]=1
    struct.pack_into('<f',state,24,1.0)
    actions=[(0,5,16384)]+[(25+13*i,5,64) for i in range(slot-1)]
    actions+=[(i,5,16384) for i in (64,86,108,178)]
    # No pause, reset, cutscene skip or save loading. Exercise gameplay only after the intro.
    # The introductory interaction needs a forward triangle press. Repeat across
    # variable cutscene lengths. R2 is also an analogue input in the pad ABI.
    for i in range(3200,length-start-220,200):
        actions.extend([(i,56,512,128,0),(i+56,12,4096,128,0),(i+83,10,4096,128,0),
                        (i+108,5,32768),(i+122,5,32768),(i+137,5,32768),(i+152,5,32768),
                        (i+168,5,1024),(i+180,5,1024)])
    if alternate:
        # Revisit only the checkpoint just created here. Pan in both directions
        # to ask the game itself for draw states occluded on the first pass.
        actions=actions[:slot]+[(i,5,16384) for i in (55,73,137,197)]
        for i in range(300,length-start-130,190):
            actions.extend([(i,45,0,128,100,200,128),(i+48,4,32768),(i+61,4,32768),
                            (i+76,45,0,128,128,55,128),(i+130,4,1024),(i+142,4,32768)])
    with path.open('xb') as f:
        f.write(b'FPAD0001'+state)
        for frame in range(length):
            v=bytearray(state)
            for offset,duration,buttons,*axis in actions:
                if offset<=frame-start<offset+duration:
                    struct.pack_into('<I',v,0,buttons)
                    v[8:10]=bytes((255 if buttons&256 else 0,255 if buttons&512 else 0))
                    if axis:v[4:4+len(axis)]=bytes(axis)
            tick=1000000+33333*frame
            struct.pack_into('<Q',v,80,tick)
            f.write(struct.pack('<IBBBBQ',frame,1,1,1,0,tick)+v)
        f.write(struct.pack('<IBBBBQ',length,255,0,0,0,0))

class Journey:
    def __init__(self,folder,slot,span=1000):
        self.folder=folder
        self.slot=slot
        self.span=span
        self.events={}
        self.last=None
        self.abort=False
        self.anchor=None
        self.begin=None
        self.changed=0
        self.path=folder/'_SaveData'/TITLE/f'i38-slot{slot}-game-autosave'/'game.save'
        require(not self.path.exists(),'New Game requires an empty slot')
    def poll(self,n):
        if n>1650 and not self.events:self.abort=True
        try:
            stamp=self.path.stat().st_mtime_ns
            if stamp==self.last:return
            data=self.path.read_bytes()
        except OSError:return
        codes=re.findall(rb'CHK_[A-Za-z0-9_]+',data)
        if len(data)<100000 or not codes:return
        if b'JUNGLE_COMBAT_01' in data:
            if not snapshot(self.folder/'_SaveData',self.slot,self.folder.parent/'anchor'):return
        self.last=stamp
        for code in codes:
            code=code.decode()
            if code in self.events:continue
            self.events[code]=n
            if code.endswith('JUNGLE_COMBAT_START'):self.begin=n
            if code.endswith('JUNGLE_COMBAT_01'):self.anchor=n
            say(f'New Game slot {self.slot} | frame {n} | {code}')
            (self.folder/'journey.json').write_text(json.dumps(self.events,indent=2))
    def validate(self,n):
        require(self.begin and self.anchor and self.begin<self.anchor and n>=self.anchor+self.span,
                'Incomplete opening. Missing fresh New Game or continuous combat evidence.')


def snapshot(saves,slot,dest):
    import shutil
    if dest.is_dir():return True
    rel=Path(TITLE)/f'i38-slot{slot}-game-autosave'/'game.save'
    try:
        data=(saves/rel).read_bytes()
        if len(data)<100000 or b'JUNGLE_COMBAT_01' not in data:return False
        tmp=dest.with_suffix('.pending')
        shutil.copytree(saves,tmp,dirs_exist_ok=True)
        if (tmp/rel).read_bytes()!=data:return False
        tmp.rename(dest)
        return True
    except OSError:return False
