"""Test only the independent LCD probe by decoding GPIO writes."""
from pathlib import Path
import sys, zipfile
import check_project as cp
base=Path(__file__).resolve().parents[1]
with zipfile.ZipFile(base/'Score16_R4.pdsprj') as main, zipfile.ZipFile(base/'LCDTest.pdsprj') as test:
    assert test.testzip() is None and main.namelist()==test.namelist()
    for f in test.namelist():
        raw=main.read(f)
        if f in ['ROOT.DSN','ROOT.CDB']: assert raw.count(b'Build/Score16.hex')==1
        assert raw.replace(b'Build/Score16.hex',b'Build/LCDTest.hex')==test.read(f)
print('PASS LCDTest.pdsprj changes only the program file in the verified circuit')
sys.argv[1:]=[str(base/'Build'/'LCDTest.hex')]
from run_hex import Uc,UC_ARCH_ARM,UC_MODE_THUMB,UC_MODE_MCLASS,UC_CPU_ARM_CORTEX_M3
from run_hex import UC_ARM_REG_SP,UC_HOOK_MEM_WRITE,flash,ram,entry,sp,code,Bus,B,C,w
u=Uc(UC_ARCH_ARM,UC_MODE_THUMB|UC_MODE_MCLASS)
u.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M3)
u.mem_map(flash,65536);u.mem_write(flash,code)
u.mem_map(ram,20480);u.mem_map(0xe000e000,4096);u.mem_map(0x40000000,0x24000)
u.reg_write(UC_ARM_REG_SP,sp)
for port in [B,C]:
    for reg in [port,port+4]:u.mem_write(reg,w(0x44444444))
bus=Bus(None)
trace=bus.trace[0x3c]
led=[]
def write(u,access,a,size,val,ctx):
    if a in [C+16,C+20]:
        if val==8192:led.append(int(a==C+20))
    if a==B+12:
        assert val in (0,64,128,192)
        bus.signal(val)
        if trace.pixels==2048 and trace.cmd[-1]==0xA4:u.emu_stop()
u.hook_add(UC_HOOK_MEM_WRITE,write,begin=B,end=C+20)
u.emu_start(entry,flash+65536,count=35000000,timeout=30000000)
assert all(x==0x78 for x in bus.attempts)
assert 0xa5 in trace.cmd and trace.cmd[-1]==0xa4
assert trace.pixels==2048 and trace.first_frame==bytes([255])*1024
assert trace.data==bytes(255 if ((x//8)^p)&1 else 0 for p in range(8) for x in range(128))
assert led[-2:]==[1,0]
print('PASS PC13 low then high, 3C / 0x78 only, all-on then exact 8x8 checkerboard (2048 bytes total)')
