"""Run a Score16 firmware image directly. The emulated inputs are MMIO events;
no C objects or handwritten game implementation are linked to the binary."""
from pathlib import Path
import struct, sys, hashlib
from types import SimpleNamespace
from intelhex import IntelHex
from unicorn import *
from unicorn.arm_const import *
here = Path(__file__).resolve().parent
root = here.parent if here.name.lower() == 'tests' else here / 'Score16'
p = Path(sys.argv[1]) if len(sys.argv)>1 else root / "Build" / "Score16.hex"
ih = IntelHex(str(p))
flash, ram = 0x08000000, 0x20000000
assert flash==ih.minaddr() and ih.maxaddr()<flash+65536
code = ih.tobinstr()
sp,entry=struct.unpack_from('<II',code)
assert ram<sp<=ram+20480 and sp%8==0
assert flash<entry<flash+len(code) and entry&1
print(f'HEX decoded and checksum OK. {len(code)} B, SP={sp:#010x}, reset={entry:#010x}, hash={hashlib.sha256(code).hexdigest()[:12]}')
TIM2,TIM3 = 0x40000000,0x40000400
AFIO,A,B,C,U,RCC = 0x40010000,0x40010800,0x40010c00,0x40011000,0x40013800,0x40021000
pins=[None,(A,15),(B,10),(B,11),(B,12),(B,13),(B,14),(B,15),(B,1),(B,5)]
def w(i):return struct.pack('<I',i&0xffffffff)

# A passive decoder records bytes even with an absent display. This proves
# traffic on PB6/PB7, not that an absent or NACKing OLED has displayed anything.
BOARD = b'HSI8-FALLBACK' in code
class Trace:
    def __init__(self):
        self.data=bytearray([207])*1024
        self.written=set()
        self.transfers=0
        self.on_at=None
        self.cmd=[]
        self.page=self.col=self.pixels=0
        self.single=True
        self.first_frame=None
    def add(self,tx):
        if len(tx)<2: return
        self.transfers+=1
        if tx[0]==0:
            self.single=self.single and len(tx)==2
            for v in tx[1:]:
                if v==0xAF and self.on_at is None:self.on_at=self.pixels
                self.cmd.append(v)
                if v&0xF0==0xB0:self.page=v&15
                if v&0xF0==0x00:self.col=(self.col&0xF0)|v
                if v&0xF0==0x10:self.col=(self.col&15)|((v&15)<<4)
        elif tx[0]==0x40:
            assert len(self.cmd)>=3 and self.cmd[-3]&0xf8==0xB0, self.cmd[-6:]
            assert [self.cmd[-2]>>4,self.cmd[-1]>>4]==([0,1] if BOARD else [1,0]), self.cmd[-3:]
            for v in tx[1:]:
                assert 0<=self.page<=7 and 0<=self.col<128, (self.page,self.col)
                ptr=self.page*128+self.col
                self.written.add(ptr)
                self.data[ptr]=v
                self.pixels+=1
                self.col+=1
                if self.pixels==1024:self.first_frame=bytes(self.data)
        else:raise AssertionError(tx)
    def verify(self,ref):
        assert self.on_at==(1024 if BOARD else 0),('0xAF sent after byte count',self.on_at)
        assert len(self.written)==1024 and self.first_frame==ref, ('first frame mismatch',self.pixels,len(self.written))
        assert self.data==ref, 'READY frame mismatch'
        assert b'\x8d\x14' in bytes(self.cmd), 'charge pump command missing'
        assert BOARD or self.single, 'expected one command per STOP'

class Bus:
    def __init__(self,addr):
        self.addr=addr
        self.previous=192
        self.tx=None
        self.accepted=False
        self.ack=False
        self.attempts=[];self.first_tx=[];self.ignore_first=False
        self.trace={0x3c:Trace(),0x3d:Trace()}
        self.transfers=0
    def signal(self,new):
        old=self.previous
        self.previous=new&192
        if old&new&64 and ((old^new)&128):
            if new&128:
                if self.tx:
                    assert self.tx[0] in (0x78,0x7a),self.tx
                    if len(self.first_tx)<5:self.first_tx.append(bytes(self.tx))
                    self.trace[self.tx[0]>>1].add(self.tx[1:])
                    self.transfers+=1
                self.tx=None
            else:
                self.tx=[];self.n=self.val=0;self.accepted=False
            self.ack=False
        elif self.tx is not None:
            if new&64 and not old&64:
                if self.n<8:
                    self.val=self.val*2+int(bool(new&128))
                    self.n+=1
                else:
                    if self.tx==[]:
                        self.attempts.append(self.val)
                        self.accepted=(self.addr is not None and self.val==self.addr*2)
                    self.ack=self.accepted and not (self.ignore_first and self.transfers==0)
                    self.tx.append(self.val)
                    self.n=self.val=0
            elif not new&64:self.ack=False
        return self.previous & (64 if self.ack else 192)
class Emu:
    def __init__(self,scenario,addr=None,offset=65000,hse=True,ignore_first=False):
        u=self.u=Uc(UC_ARCH_ARM,UC_MODE_THUMB|UC_MODE_MCLASS)
        u.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M3)
        u.mem_map(flash,65536,UC_PROT_READ|UC_PROT_EXEC)
        u.mem_write(flash,code)
        u.mem_map(0,65536,UC_PROT_READ|UC_PROT_EXEC)
        u.mem_write(0,code)
        u.mem_map(ram,20480,UC_PROT_READ|UC_PROT_WRITE)
        u.mem_write(ram,bytes([0xA5])*20480)
        u.mem_map(0xe000e000,4096)
        u.mem_map(0x40000000,0x24000)
        self.reg={U:0xc0,RCC:0x83,TIM2+44:65535,TIM3+44:65535}
        for a in (A,B,C):
            self.reg[a]=self.reg[a+4]=0x44444444
            self.reg[a+12]=0
            self.reg[a+8]=65535
        if not BOARD:
            # All nine R4 momentary sources drive zero at rest.
            for base,pin in pins[1:]:self.reg[base+8]&=~(1<<pin)
        for a,val in self.reg.items():u.mem_write(a,w(val))
        u.reg_write(UC_ARM_REG_SP,sp)
        u.hook_add(UC_HOOK_MEM_READ,self.read,begin=TIM2+36,end=TIM2+36)
        u.hook_add(UC_HOOK_MEM_READ,self.read,begin=U+4,end=U+4)
        u.hook_add(UC_HOOK_MEM_WRITE,self.write,begin=TIM2,end=0x40023fff)
        if hse:
            u.hook_add(UC_HOOK_MEM_READ,self.clock,begin=RCC,end=RCC+4)
        self.hse=hse
        self.rx=0;self.t=0;self.offset=offset;self.done=False;self.steps=scenario(self)
        self.bus=Bus(addr);self.scoreptr=None
        self.bus.ignore_first=ignore_first
        self.trace=[];self.log=bytearray();self.access=set();self.tones=[]
        try:u.emu_start(entry,flash+65536,count=500000000,timeout=120000000)
        finally:
            if not self.done:
                print(f'PC={u.reg_read(UC_ARM_REG_PC):#x} SP={u.reg_read(UC_ARM_REG_SP):#x} ms={self.t}')
                print('UART:',self.txt[-1200:])
                print('last GPIO states:',self.tones[-30:])
                print('I2C:',self.bus.attempts[:5],self.bus.transfers)
                if self.scoreptr:print('last Score:',self.score)
        assert self.done
    @property
    def txt(self):return bytes(self.log).decode('ascii','replace')
    @property
    def score(self):
        if not self.scoreptr:
            buf=self.u.mem_read(ram,20480)
            pos=buf.find(w(600000)+bytes(14)+bytes([10,1]))
            assert pos>=0,'Score initial state not found'
            self.scoreptr=ram+pos
        raw=self.u.mem_read(self.scoreptr,109)
        out=SimpleNamespace(**dict(zip('ms alarm dialog note a b fa fb swap state ot screen minutes extra edit'.split(),struct.unpack_from('<IHHH11B',raw))))
        out.used=raw[86];out.msg=bytes(raw[87:]).split(b'\0')[0]
        return out
    def expect(self,**kv):
        state=self.score
        for field,v in kv.items():
            assert getattr(state,field)==v,(field,v,state)
    def write(self,u,access,a,size,val,ctx):
        self.access.add(a)
        self.reg[a]=val
        if a==U+4:self.log.append(val&255)
        base=a&~0x3ff
        if base in (A,B,C) and a-base in (16,20):
            old=self.reg[base+12]
            new=(old & ~(val>>16) | (val&65535)) if a-base==16 else old&~val
            self.reg[base+12]=new
            if base!=B or not ((val|(val>>16))&192):u.mem_write(base+12,w(new))
            if base==B and (new^old)&192:
                scl_sda=self.bus.signal(new)
                self.reg[B+8]=(self.reg[B+8]&~192)|scl_sda
                u.mem_write(B+8,w(self.reg[B+8]))
    def clock(self,u,access,a,size,val,ctx):
        if a==RCC:
            cr=self.reg[RCC]
            if cr&65536:cr|=131072
            u.mem_write(RCC,w(cr))
        elif a==RCC+4:
            cfgr=self.reg.get(a,0)
            if cfgr&3==1:cfgr|=4
            u.mem_write(a,w(cfgr))
    def read(self,u,access,a,size,val,ctx):
        if a==U+4:
            u.mem_write(U,w(0xc0));u.mem_write(U+4,w(self.rx))
            return
        mode=self.reg[B]&15
        if mode in (1,2,3):
            tone = 'HIGH' if self.reg[B+12]&1 else 0
        elif mode in (9,10,11):
            g=self.reg.get
            assert g(TIM3,0)&1 and (g(TIM3+32,0)&0x300)==0x100
            assert g(TIM3+28,0)&0x73==0x60
            arr=g(TIM3+44)+1; duty=g(TIM3+60,0)
            assert abs(duty*2-arr)<=1
            tone=round(8000000/(g(TIM3+40,0)+1)/arr)
        else:tone=0
        if not self.tones or self.tones[-1][1]!=tone:
            self.tones.append((self.t,tone))
        try:dt=next(self.steps)
        except StopIteration:
            self.done=True;u.emu_stop();return
        assert 0<=dt<=5000
        self.t+=dt
        u.mem_write(a,w((self.t+self.offset)&65535))
    def check(self):
        g=self.reg.get
        assert g(TIM2,0)&1 and g(TIM2+40,0)==7999 and g(TIM2+44)==65535
        assert g(RCC+28,0)&1 and g(RCC+24,0)&0x401d==0x401d
        assert ((g(AFIO+4,0)>>24)&7)==2 and ((g(AFIO+4,0)>>10)&3)==0
        for base,pin in pins[1:]:
            assert ((g(base+4*(pin//8))>>(pin%8*4))&15)==8,(base,pin)
            assert bool(g(base+12)&(1<<pin))==BOARD, (base,pin,'wrong pull direction')
        assert (g(A+4)>>4)&15 in (9,10,11)
        assert g(U+12)&0x200c==0x200c and g(U+8)==833
        assert (g(B)>>24)==0x66
        assert g(B+4)&255==0x44
        assert g(A)==0x44444444
    def down(self,key,status):
        base,pin=pins[int(key)]
        self.reg[base+8]=(self.reg[base+8]&~(1<<pin)) | (int((not status) if BOARD else status)<<pin)
        self.u.mem_write(base+8,w(self.reg[base+8]))
    def sleep(self,n,step=1):
        while n>0:
            yield min(n,step)
            n-=step
    def keys(self,s,ms=58):
        for k in s:
            self.down(k,True)
            yield from self.sleep(ms)
            self.down(k,False)
            yield from self.sleep(ms)
    def serial(self,s):
        for c in s:
            self.rx=ord(c)
            self.u.mem_write(U,w(0xe0))
            yield from self.sleep(105)
            assert self.u.mem_read(U,1)[0]==0xc0, "unread serial data"

def controls(m):
    yield from m.sleep(500)
    m.check();m.expect(ms=600000,state=0,a=0,b=0)
    print('clock banner:',repr(m.txt[:40]))
    clk = ('HSE8' if m.hse else 'HSI8-FALLBACK') if BOARD else 'HSI8-SIM'
    assert clk in m.txt
    if BOARD: assert m.bus.attempts[:2]==[0x78,0x7a]
    else: assert m.bus.attempts[0]==0x78
    m.down(2,True);yield from m.sleep(8);m.down(2,False);yield from m.sleep(40)
    if not BOARD:
        m.expect(a=1)
        yield from m.keys('8')
    m.expect(a=0)
    yield from m.keys('2',300)
    m.expect(a=1)
    yield from m.keys('34567')
    m.expect(a=6,b=6,used=6)
    yield from m.keys('928')
    m.expect(a=6,b=3,swap=1,used=5)
    yield from m.keys('95968')
    m.expect(a=6,b=3,fa=1,fb=0,used=6)
    yield from m.keys('978')
    m.expect(a=6,b=3,fa=1,fb=0,used=6)
    yield from m.keys('97')
    m.expect(screen=4)
    yield from m.sleep(11000,1000)
    m.expect(screen=0,a=6,b=3)
    yield from m.keys('971')
    m.expect(screen=0,a=0,b=0,fa=0,fb=0,swap=0,used=0)
    print('PASS emulated', 'active-low' if BOARD else 'active-high', 'keys: debounce, long hold, six keys, swap, undo, fouls, cancel/timeout/clear')
    yield from m.keys('93'+'2'*9+'1')
    m.expect(ms=60000,minutes=1,state=0)
    yield from m.keys('417')
    assert m.score.state==1 and 59710<m.score.ms<59900,m.score
    yield from m.sleep(5000,50)
    yield from m.keys('1')
    m.expect(state=2,a=3,b=3)
    paused=m.score.ms
    yield from m.sleep(75000,5000)
    yield from m.keys('86')
    m.expect(state=2,a=3,b=2,ms=paused)
    yield from m.keys('1')
    m.expect(state=1,a=3,b=2)
    yield from m.sleep(m.score.ms-150,1000)
    yield from m.sleep(10)
    assert m.score.state==1 and 90<=m.score.ms<=150,m.score
    yield from m.sleep(210)
    m.expect(state=3,a=3,b=2,ms=0)
    assert m.score.alarm>2800
    yield from m.sleep(3100)
    m.expect(alarm=0,ms=0)
    assert m.tones[-1][1]==0 and any(v for t,v in m.tones if t>m.t-3500)
    tones=[(now,v) for now,v in m.tones if now>m.t-3500]
    assert len(tones)==8
    assert [t-tones[0][0] for t,v in tones]==[0,420,750,1170,1500,1920,2250,2670]
    assert [v for t,v in tones if v]==['HIGH','HIGH']+([2000]*2 if BOARD else ['HIGH']*2)
    print('PASS 1-minute run, pause for 75s, correction, 16-bit timer wraps, timed alarm:',m.tones[-10:])
    yield from m.keys('9431')
    m.expect(state=1,ot=1,a=3,b=2,extra=2)
    assert 119850<=m.score.ms<=120000
    yield from m.sleep(119800,4000)
    yield from m.sleep(350)
    m.expect(ms=0,state=3,ot=1)
    assert m.score.alarm>0
    yield from m.keys('1')
    m.expect(ms=0,state=3,ot=1,alarm=0)
    yield from m.keys('971')
    m.expect(ms=60000,state=0,ot=0,used=0,a=0,b=0)
    print('PASS 2-minute OT, retain scores, mute, new match')
    yield from m.serial('234567928')
    m.expect(a=6,b=3,swap=1)
    yield from m.sleep(300)
    assert m.txt
    print('PASS USART1 9600 bps key commands and TX:',repr(m.txt[-330:]))

# Assemble the golden PBM exactly in native OLED page order.
def golden():
    pbm = root/'Tests'/('board_ready.pbm' if BOARD else 'ready.pbm')
    if not pbm.exists(): pbm=here/'ready.pbm'
    if not pbm.exists(): pbm=p.resolve().parents[1]/'Tests'/'ready.pbm'
    if not pbm.exists(): pbm=here/'Score16'/'Tests'/'ready.pbm'
    fields=pbm.read_text().split()
    assert fields[:3]==['P1','128','64']
    bits=[1-int(x) for x in fields[3:]]
    assert len(bits)==8192
    return bytes(sum(bits[y*128+x]<<(y%8) for y in range(page*8,page*8+8)) for page in range(8) for x in range(128))

after_k4=[]
def screen(m):
    yield from m.sleep(800)
    m.check();m.expect(ms=600000,state=0,a=0,b=0)
    targets=(m.bus.addr or 0x3c,)
    if not BOARD:
        assert m.bus.trace[0x3c if targets[0]==0x3d else 0x3d].pixels==0
        assert m.bus.first_tx[:2]==[bytes([0x78,0,0xae])]*2, m.bus.first_tx
        if m.bus.addr!=0x3c:assert 0x7a in m.bus.attempts
        print('I2C warmup+retry:',[tx.hex() for tx in m.bus.first_tx], 'UART:',repr(m.txt[-120:]))
    ack='ACK 0x%02X'%m.bus.addr if m.bus.addr else 'no ACK, bus trace only'
    if m.bus.ignore_first: ack+=' after dropped warmup'
    print('I2C',ack,'decoded bytes:',[(hex(k),r.pixels,r.on_at) for k,r in m.bus.trace.items()])
    ref=golden()
    for a in targets:
        r=m.bus.trace[a]
        r.verify(ref)
    yield from m.keys('4')
    yield from m.sleep(450)
    m.expect(a=3,b=0)
    for a in targets:
        r=m.bus.trace[a]
        assert r.data!=ref and r.data[3*128:4*128]!=ref[3*128:4*128]
        if after_k4: assert bytes(r.data)==after_k4[0], 'K4 framebuffer mismatch'
        else:after_k4.append(bytes(r.data))
        print(f'PASS {ack}, traced 0x{a:02X}, READY 1024/1024 exact and K4 update, 0xAF after {r.on_at} data bytes, {r.transfers} transfers, K4 frame sha256={hashlib.sha256(r.data).hexdigest()[:12]}')

    if not BOARD:
        r=m.bus.trace[targets[0]]
        now=bytes(r.data)
        before=len(r.cmd)
        yield from m.serial("W")
        yield from m.sleep(180)
        assert 0xA5 in r.cmd[before:], 'missing white-screen test'
        prior=r.pixels
        yield from m.serial("I")
        # Inspect the restored note before its 1200 ms lifetime expires.
        yield from m.sleep(135)
        m.expect(a=3,b=0)
        assert b'\xa4' in bytes(r.cmd[before:])
        assert r.data==now, (r.pixels,prior)
        print(f'PASS {ack}: W all on, I restores K4 frame, points retained')

def acceptance(m):
    yield from m.sleep(500)
    m.check();m.expect(ms=600000,state=0)
    for i in range(20):
        j=i%6
        yield from m.keys(str(2+j))
        m.expect(a=(j+1 if j<3 else 0),b=(0 if j<3 else j-2),used=1)
        yield from m.keys('928')
        m.expect(a=0,b=0,swap=(i+1)%2,used=0)
    print('PASS 20 GPIO scoring + screen swap + undo cycles')
    yield from m.keys('41')
    m.expect(a=3,state=1)
    remaining=m.score.ms
    assert 599850<remaining<600000
    yield from m.sleep(remaining-500,5000)
    yield from m.sleep(499)
    m.expect(ms=1,state=1,a=3,alarm=0)
    yield 1
    m.expect(ms=0,state=3,a=3,alarm=3000)
    print('PASS default 600000 simulated milliseconds, final 1 ms and exact expiry, score retained')

if __name__=='__main__':
    Emu(screen,addr=0x3c)
    Emu(screen,addr=0x3d)
    if not BOARD:
        Emu(screen,addr=0x3c,ignore_first=True)
        Emu(screen,addr=None)
    if '--oled-only' not in sys.argv:
        Emu(controls,addr=None if BOARD else 0x3C)
        if BOARD: Emu(controls,hse=False)
        Emu(acceptance,addr=None if BOARD else 0x3C)

def frozen(m):
    # A missing TIM2 tick and a missing I2C ACK must not suppress first draw.
    for n in range(600): yield 0
    m.expect(a=0,b=0,state=0,ms=600000)
    m.bus.trace[0x3c].verify(golden())
    assert 'T=WAIT NO_ACK TX=3C BUS=11 FRAME_SENT' in m.txt
    yield from m.sleep(100)
    yield from m.serial('?')
    yield from m.sleep(100)
    assert 'T=OK NO_ACK TX=3C BUS=11 FRAME_SENT' in m.txt
    yield from m.sleep(2200)
    r=m.bus.trace[0x3c]
    assert r.pixels==2048 and r.data==golden()
    yield from m.sleep(2200)
    assert r.pixels==2048
    print('PASS frozen TIM2 + no ACK: 1024/1024 exact, T=WAIT, then T=OK after TIM2 resumes and one redraw after 2 s')

if __name__=='__main__' and not BOARD:
    Emu(frozen,addr=None)
