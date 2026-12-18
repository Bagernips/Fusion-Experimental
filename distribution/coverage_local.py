"""Coverage compares demanded native record keys with the pre-session warm list."""
import csv,struct
from startup import require

class Warm:
    def __init__(self,raw,digest,driver=None):
        self.digest=digest
        require(len(raw)>=56 and raw[:12]==b'\x08\0\0\0KYWARML2' and
                struct.unpack_from('<I',raw,12)[0]==2 and
                digest(raw[:-8])==struct.unpack_from('<Q',raw,len(raw)-8)[0],'Invalid warm-list checksum or version')
        n,=struct.unpack_from('<I',raw,16)
        signature=raw[20:20+n]
        pos=20+((n+3)&~3)
        stored,sections=struct.unpack_from('<QI',raw,pos)
        require(0<sections<=3 and stored,'Empty driver cache')
        if driver:
            with driver.open('rb') as f:
                require(f.readline(160)==signature and driver.stat().st_size>=len(signature)+8+stored,'Incompatible driver cache')
        pos+=12
        for i in range(sections):
            origin,count=struct.unpack_from('<QQ',raw,pos)
            pos+=16
            require(pos+8*count<=len(raw)-8,'Truncated warm entry')
            if i==0:
                self.origin=origin
                self.keys=set(x[0] for x in struct.iter_unpack('<Q',raw[pos:pos+8*count]))
            pos+=8*count
        require(pos==len(raw)-8,'Unexpected trailing bytes')
    def contains(self,key,graphics):
        return self.digest(struct.pack('<QQQ',key,self.origin,int(graphics))) in self.keys
    def usage(self,events):
        result={}
        for kind in ('compute','graphics'):
            demanded=[int(e['key'],16) for e in events if e['event']=='precompile_'+kind]
            keys=set(demanded)-{0}
            hits=sum(self.contains(k,kind=='graphics') for k in keys)
            unknown=sum(e['event']=='create_'+kind and not int(e['key'],16) for e in events)
            result[kind]=dict(unique=len(keys),warm=hits,miss=len(keys)-hits,unkeyed_creates=unknown,
                              repeated_requests=len(demanded)-len(keys))
        return result

