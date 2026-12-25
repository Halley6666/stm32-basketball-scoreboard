"""Drive the released levels low, pulse PB10, verify K2 and compare with UART.
An absent ACK is intentional. Only the bytes driven by the core are observed."""
from run_hex import Emu,A,B,w,BOARD
from r4_extra import check_panel
assert not BOARD
def test(m):
    yield from m.sleep(850)
    m.check()
    assert m.reg[A+8]&0x8000==0 and m.reg[B+8]&0xFC22==0
    assert 'DOWN=--------- LAST=-' in m.txt
    assert 'NO_ACK TX=3C' in m.txt
    idle=m.reg[B+8]
    print('K1..9 idle at 0, no OLED ACK:',check_panel(m),m.txt.splitlines()[-1])
    m.down(2,True)
    yield from m.sleep(500)
    assert m.reg[B+8]^idle==0x400
    assert 'DOWN=-2------- LAST=K2' in m.txt and ('IDRB=%04X'%(idle|0x400)) in m.txt
    m.expect(a=1,b=0,used=1,state=0)
    print('K2 high, PB10 only:',check_panel(m),m.txt.splitlines()[-1])
    m.down(2,False)
    yield from m.sleep(75)
    yield from m.serial('?')
    yield from m.sleep(320)
    assert 'DOWN=--------- LAST=K2' in m.txt
    m.expect(a=1,b=0,used=1,state=0)
    print('K2 released:',check_panel(m),m.txt.splitlines()[-1])
    yield from m.sleep(1300)
    yield from m.serial('2')
    yield from m.sleep(370)
    assert 'DOWN=--------- LAST=U2' in m.txt
    m.expect(a=2,b=0,state=0,used=2)
    print('UART 2:',check_panel(m),m.txt.splitlines()[-1])
    yield from m.keys('81')
    yield from m.sleep(1240)
    m.expect(a=1,b=0,used=1,state=1)
    print('K8 undo, K1 start:',check_panel(m),m.txt.splitlines()[-1])
    assert 'LAST=K1' in m.txt
    print('PASS high-active direct GPIO pulses, UART and refresh even without ACK')
Emu(test,addr=None)
