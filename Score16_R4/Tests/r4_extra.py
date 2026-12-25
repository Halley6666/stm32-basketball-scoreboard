"""R4 button/display regression against a Cortex-M3 HEX image.

Run with Python 3, intelhex and unicorn. The script follows run_hex.py to
simulate GPIO edges, reconstruct OLED bytes and independently read the actual
pixel digits for each team and the clock. There is no Proteus process here.
"""
import sys
from pathlib import Path
here=Path(__file__).resolve().parent
if not (here/'run_hex.py').exists():
    sys.path.insert(0, str(here/'Score16'/'Tests'))
from run_hex import Emu,BOARD,U,pins,w
assert not BOARD, 'Use the R4 simulation HEX'
digits=[
    [62,65,65,65,62], [0,66,127,64,0], [98,81,73,73,70], [34,65,73,73,54],
    [24,20,18,127,16], [39,69,69,69,57], [62,73,73,73,50], [1,97,17,9,7],
    [54,73,73,73,54], [38,73,73,73,62]]
def frame(m):
    tr=m.bus.trace[m.bus.addr or 0x3c]
    assert len(tr.written)==1024 and tr.on_at==0
    return bytes(tr.data)

def digit(data,x,y,scale):
    glyph=[]
    for col in range(5):
        v=0
        for row in range(7):
            bits=set()
            for dx in range(scale):
                for dy in range(scale):
                    xx=x+scale*col+dx
                    yy=y+scale*row+dy
                    bits.add((data[128*(yy//8)+xx]>>(yy%8))&1)
            assert len(bits)==1,('torn digit',x,y,scale,col,row,bits)
            v|=bits.pop()<<row
        glyph.append(v)
    assert glyph in digits,('unreadable digit',x,y,scale,glyph)
    return digits.index(glyph)

def check_panel(m):
    s=m.score
    data=frame(m)
    scores=[]; fouls=[]
    for x in [3,74]:
        scores.append(sum(digit(data,x+18*k,21,3)*10**(2-k) for k in range(3)))
        fouls.append(digit(data,x+31,45,1)*10+digit(data,x+37,45,1))
    if s.swap:
        scores.reverse(); fouls.reverse()
    assert scores==[s.a,s.b] and fouls==[s.fa,s.fb],(scores,fouls,s)
    d=[digit(data,x,1,2) for x in [65,77,99,111]]
    clock=d[0]*600+d[1]*60+d[2]*10+d[3]
    assert clock==(s.ms+999)//1000,(clock,s)
    return '%02d:%02d A%03d F%02d B%03d F%02d'%(clock//60,clock%60,s.a,s.fa,s.b,s.fb)

def tap(m,key,duration=4,gap=145):
    m.down(key,1)
    yield from m.sleep(duration)
    m.down(key,0)
    yield from m.sleep(gap)

def fast(m):
    yield from m.sleep(600)
    m.expect(state=0,a=0,b=0)
    a=frame(m)
    for base,pin in pins[1:]:
        assert ((m.reg[base+4*(pin//8)]>>(pin%8*4))&15)==8 and not (m.reg[base+12]&(1<<pin)),('expected pull-down',hex(base),pin)
    assert 'DOWN=--------- LAST=-' in m.txt,m.txt[-220:]
    print('Initial:',check_panel(m))
    yield from tap(m,2,4,285)
    assert 'LAST=K2' in m.txt,m.txt[-350:]
    m.expect(state=0,a=1,b=0,used=1)
    assert frame(m)!=a
    print('PASS 4 ms K2 before start:',check_panel(m))
    # Repeated high samples with only 2 ms of release are the same press.
    for n in range(4):yield from tap(m,2,4,2)
    yield from m.sleep(145)
    m.expect(a=2,used=2)
    check_panel(m)
    yield from tap(m,2,4)
    m.expect(a=3,used=3)
    check_panel(m)
    print('PASS K2 bounce suppressed, next deliberate tap accepted')
    yield from tap(m,1,5)
    m.expect(state=1)
    yield from m.sleep(1275)
    check_panel(m)
    assert 598000<m.score.ms<599000
    yield from tap(m,1,3)
    m.expect(state=2)
    pause=m.score.ms
    old=frame(m)
    yield from m.sleep(2200,10)
    m.expect(ms=pause)
    check_panel(m)
    assert frame(m)==old
    yield from tap(m,1,5)
    m.expect(state=1)
    yield from m.sleep(1090)
    check_panel(m)
    assert m.score.ms<pause-1000
    print('PASS K1 start / pause / resume, actual clock pixels:',check_panel(m))

def holds(m):
    yield from m.sleep(700)
    m.expect(state=0,a=0,b=0)
    for key,expect in [
        (2,dict(a=1,used=1)),(3,dict(a=3,used=2)),(4,dict(a=6,used=3)),
        (5,dict(b=1,used=4)),(6,dict(b=3,used=5)),(7,dict(b=6,used=6)),
        (8,dict(b=3,used=5)),(9,dict(screen=1)),(5,dict(screen=0,fa=1)),
        (9,dict(screen=1)),(6,dict(screen=0,fb=1)),(1,dict(state=1))]:
        prev=frame(m)
        m.down(key,1)
        yield from m.sleep(725)
        m.expect(**expect)
        assert frame(m)!=prev,('display unchanged after hold',key,expect)
        check_panel(m)
        m.down(key,0)
        yield from m.sleep(135)
        m.expect(**expect)
    print('PASS K1..K9 held 725 ms, one action each, foul counters:',check_panel(m))

class Pinned(Emu):
    def __init__(self,scenario,num):
        self.stuck=num;self.set_before_init=False
        super().__init__(scenario,addr=0x3c)
    def write(self,u,access,a,size,val,ctx):
        super().write(u,access,a,size,val,ctx)
        if not self.set_before_init:
            self.set_before_init=True
            self.down(self.stuck,1)

def jam(m):
    yield from m.sleep(550)
    m.expect(state=0,a=0,b=0)
    assert m.set_before_init
    t=frame(m)
    k=3 if m.stuck==2 else 2
    yield from tap(m,k,200)
    m.expect(a=k-1,state=0,used=1)
    assert frame(m)!=t
    check_panel(m)
    yield from tap(m,k,4)
    m.expect(a=2*(k-1),used=2)
    check_panel(m)
    if m.stuck==1:
        yield from m.serial('1')
        m.expect(state=1)
    else:
        yield from tap(m,1)
        m.expect(state=1)
    yield from m.sleep(1100)
    print('PASS K%d high since reset, K%d still scores, %s starts:'%(m.stuck,k,'serial 1' if m.stuck==1 else 'K1'),check_panel(m))

def serial(m):
    yield from m.sleep(700)
    m.expect(state=0,a=0,b=0)
    old=frame(m)
    yield from m.serial('2')
    yield from m.sleep(200)
    assert 'LAST=U2' in m.txt,m.txt[-350:]
    m.expect(a=1,used=1)
    assert frame(m)!=old
    check_panel(m)
    yield from m.serial('3495968')
    yield from m.sleep(200)
    m.expect(a=6,b=0,fa=1,fb=0)
    check_panel(m)
    yield from m.serial('1')
    yield from m.sleep(1260)
    m.expect(state=1)
    assert 598000<m.score.ms<599000
    print('PASS serial 234959681, scoring, foul, undo, start:',check_panel(m))

def frozen(m):
    for _ in range(600):yield 0
    m.expect(state=0,a=0,b=0)
    old=frame(m)
    m.down(2,1)
    for _ in range(8):yield 0
    m.down(2,0)
    for _ in range(195):yield 0
    m.expect(a=1)
    assert frame(m)!=old
    check_panel(m)
    m.rx=ord('3')
    m.u.mem_write(U,w(0xe0))
    for _ in range(200):yield 0
    m.expect(a=3)
    print('PASS frozen TIM2, K2 + serial 3:',check_panel(m))

if __name__=='__main__':
    cases={'fast':fast,'holds':holds,'serial':serial,'frozen':frozen}
    subset=sys.argv[2:]
    for name,test in cases.items():
        if not subset or name in subset:Emu(test,addr=0x3c)
    if not subset or 'jam' in subset:
        for k in range(1,10):Pinned(jam,k)
