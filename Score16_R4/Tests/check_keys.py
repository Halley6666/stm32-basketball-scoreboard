"""Test KeyTest.pdsprj, then observe LED + all 9 keys on the actual HEX."""
from pathlib import Path
import zipfile,sys
base=Path(__file__).resolve().parents[1]
sys.argv[1:]=[str(base/'Build'/'KeyTest.hex')]
from run_hex import Emu,A,B,C,UC_HOOK_MEM_READ
from r4_extra import digit,frame
with zipfile.ZipFile(base/'Score16_R4.pdsprj') as main,zipfile.ZipFile(base/'KeyTest.pdsprj') as key:
    assert main.namelist()==key.namelist() and key.testzip() is None
    for f in key.namelist():
        b=main.read(f)
        if f in ['ROOT.CDB','ROOT.DSN']:assert b.count(b'Build/Score16.hex')==1
        assert b.replace(b'Build/Score16.hex',b'Build/KeyTest.hex')==key.read(f)
print('PASS identical circuit with KeyTest.hex path in DSN + CDB')
class Probe(Emu):
    def write(self,u,access,a,size,val,ctx):
        if not hasattr(self,'reader'):
            self.reader=u.hook_add(UC_HOOK_MEM_READ,self.scan,begin=A+8,end=A+8)
        return super().write(u,access,a,size,val,ctx)
    def scan(self,u,access,a,size,val,ctx):
        try:next(self.steps)
        except StopIteration:
            self.done=True
            u.emu_stop()
def exercise(m):
    yield from range(130)
    init=frame(m)
    assert m.reg[C+12]&(1<<13)
    for k in range(1,10):
        x,y=2+42*((k-1)%3),16+16*((k-1)//3)
        m.down(k,True)
        yield from range(90)
        on=frame(m)
        assert digit(on,111,3,1)==k and not m.reg[C+12]&(1<<13)
        m.down(k,False)
        yield from range(90)
        off=frame(m)
        assert digit(off,111,3,1)==k and m.reg[C+12]&(1<<13)
        assert init[256:]==off[256:]
        want=bytearray(off)
        for xx in range(x,x+40):
            want[y//8*128+xx]^=255
            want[y//8*128+128+xx]^=127
        assert want==on
        print(f'PASS K{k} highlighted, D1 low when down, LCD retains LAST K{k} after release')
Probe(exercise,addr=0x3c)
