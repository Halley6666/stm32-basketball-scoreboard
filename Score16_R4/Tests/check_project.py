"""Offline structural checks for the original Score16 distribution.
The functional tests are separate. Reading a schematic cannot substitute
for running Proteus. Parser portions based on RACErace/pdsprj-auto (MIT).
"""
from pathlib import Path
import struct,re,zipfile,os,hashlib,sys
from struct import unpack_from
from types import SimpleNamespace
base=Path(__file__).resolve().parents[1]
assert __debug__,'Run without -O so checks remain enabled.'
def load(path):
 with zipfile.ZipFile(path) as f:
  return [f.read(name) for name in ['ROOT.DSN','ROOT.CDB','PROJECT.XML']]
U=2540
FF=255
def u16(d, o): return struct.unpack_from('<H', d, o)[0]
def u32(d, o): return struct.unpack_from('<I', d, o)[0]
def i32(d, o): return struct.unpack_from('<i', d, o)[0]
def p16(v): return struct.pack('<H', v)
def p32(v): return struct.pack('<I', v)



def parse_record(d, o):
    p = o; blocks = []
    for _ in range(4):
        if p + 5 > len(d) or d[p] != FF: return None
        ln = u32(d, p + 1)
        if not (0 <= ln <= 10000) or p + 5 + ln + 34 > len(d): return None
        text = d[p + 5:p + 5 + ln]
        ax, ay = i32(d, p + 5 + ln), i32(d, p + 9 + ln)
        anchor_off = p + 5 + ln - o            # 相对记录起点（与 marker_off / tail_start 同一口径）
        q = p + 5 + ln + 8
        if d[q + 26:q + 26 + 13] != b'Default Font\x00': return None
        ns = q + 26 + 13
        ne = d.find(b'\x00', ns, ns + 40)
        if ne < 0: return None
        p = ne + 1 + 4
        blocks.append(dict(text=text.decode('latin1'), anchor=(ax, ay), anchor_off=anchor_off,
                           fixed=d[q:q + 26], attr=d[ns:ne].decode('latin1'), tail4=d[ne + 1:ne + 5]))
    if p + 4 > len(d): return None
    pc, nl = u16(d, p), u16(d, p + 2)
    if not (0 < pc <= 300 and 0 < nl <= 60) or p + 12 + nl > len(d): return None
    return dict(blocks=blocks, pins=pc, dev=d[p + 4:p + 4 + nl].decode('latin1'),
                origin=(i32(d, p + 4 + nl) / U, i32(d, p + 8 + nl) / U),
                marker_off=p - o, tail_start=p + 12 + nl - o)



def find_records(d):
    """记录起点：首块属性名 == COMPONENT ID，且四个块 + 器件标记 + 尾部能完整解析"""
    res = []
    for m in re.finditer(rb'\xff', d):
        i = m.start()
        if i + 5 >= len(d): continue
        ln = u32(d, i + 1)
        if not (0 <= ln <= 40): continue
        if not all(32 <= c < 127 for c in d[i + 5:i + 5 + ln]): continue
        q = i + 5 + ln + 8 + 26
        if d[q:q + 13] != b'Default Font\x00': continue
        ne = d.find(b'\x00', q + 13, q + 13 + 40)
        if ne < 0 or d[q + 13:ne] != b'COMPONENT ID': continue
        if parse_record(d, i) is None: continue
        res.append(i)
    return res


# ---------------- CDB 文法 ----------------
def parse_cdb(c, refs=()):
    n = c[0x5F]; start = 0x63
    for ref in refs:
        tag = p16(len(ref)) + ref.encode('latin1')
        found = False
        for m in re.finditer(re.escape(tag), c):
            ent = m.start() - 16
            if ent < 0x20 or ent + 20 > len(c): continue
            pc = u32(c, m.start() + len(tag))
            if 0 < pc <= 400 and c[ent - 4] >= len(refs):
                start, n = ent, c[ent - 4]; found = True; break
        if found: break          # 首个成功锚定的引用即停止（旧写法用 start != 0x63 判据，
                                 # 而 U1 的锚点恰好就是 0x63，会继续被后续误匹配带偏）
    entries, p = [], start
    for _ in range(n):
        if p + 20 > len(c): break
        rl = u16(c, p + 0x10)
        if p + 0x12 + rl + 4 > len(c): break
        ref = c[p + 0x12:p + 0x12 + rl].decode('latin1')
        pc = u32(c, p + 0x12 + rl); q = p + 0x12 + rl + 4; pins = []
        for _k in range(pc):
            if q + 2 > len(c):
                break
            l1 = u16(c, q); nm = c[q + 2:q + 2 + l1].decode('latin1'); q += 2 + l1
            if q + 2 > len(c):
                break
            l2 = u16(c, q); nu = c[q + 2:q + 2 + l2].decode('latin1'); q += 2 + l2
            pins.append((nm, nu))
        el = q + 12 - p
        entries.append(dict(off=p, ref=ref, pins=pins, len=el, raw=c[p:p + el]))
        p += el
    return entries, p, start, n



TEMPLATE = bytes.fromhex('001d00000000c09e0000' '004000' '0001' 'ffffff00ffffff00' '02' '7f' '57495245' '000000')



def parse(d, off):
    """解析 off 处的导线对象 → {'n': 顶点数, 'len': 对象长度, 'points': [(x, y) mil]}"""
    n = struct.unpack_from('<H', d, off + 32)[0]
    pts = [tuple(v / U for v in struct.unpack_from('<ii', d, off + 34 + 8 * k)) for k in range(n)]
    return {'n': n, 'len': 34 + 8 * n, 'points': pts}



def def_block(d, dev):
    """库内器件定义块：只在库区（第一个 FF ISIS 段标记之前）找，且厂商时间戳须落在 0x40000000..0x80000000"""
    m1 = d.find(bytes([0xff]) + b'ISIS CIRCUIT FILE')
    if m1 < 0: m1 = len(d)
    tag = struct.pack('<H', len(dev)) + dev.encode('latin1')
    ents = []
    for m in re.finditer(re.escape(tag), d[:m1]):
        o = m.start(); q = o + len(tag)
        if q + 4 > m1: continue
        ts = u32(d, q)
        if 0x40000000 < ts < 0x80000000:
            ents.append((o, ts))
    if not ents: return None
    ents.sort()
    o, ts = ents[0]
    hdr = 2 + len(dev) + 4 + 9          # <u16 名长><名><u32 ts><9B>
    if o + hdr + 4 > m1: return None
    body = u32(d, o + hdr)
    length = hdr + body
    if not (20 < length <= m1 - o): return None
    return dict(off=o, ts=ts, length=length, raw=d[o:o + length].hex())


L=SimpleNamespace(**globals())
wires=defblock=L

import xml.etree.ElementTree as ET
from collections import defaultdict
import itertools
def tr(x,y,angle,mirror):
 if mirror&1:x=-x
 if mirror&2:y=-y
 assert angle%900==0
 for i in range(angle//900%4): x,y=-y,x
 return x,y
def inspect_proj(path,digital=True):
 z=zipfile.ZipFile(path)
 assert z.testzip() is None
 d,c,x=load(path);proj=ET.fromstring(x)
 assert proj.find('TIMESTAMP').get('RELEASE')=='901'
 assert proj.find('TIMESTAMP').get('FILEVER')=='912'
 assert d[167:171]==bytes.fromhex('85039003')
 assert c.find(b'Master Sheet')==53
 assert all(n in z.namelist() for n in ['SCRIPTS/PWRRAILS.DAT','SCRIPTS/PROPILOT.XML','GRAPHS.DAT'])
 assert b'VCC/VDD=3.3,POWER' in z.read('SCRIPTS/PWRRAILS.DAT')
 assert b'{VSS=GND}' in z.read('SCRIPTS/PWRRAILS.DAT')
 e,tail,_,n=L.parse_cdb(c)
 count=L.u32(c,tail+15);vals=tail+23;data={}
 for i in range(1,count+1):
  assert unpack_from('<4I',c,vals)==(1,0,0,0)
  vals+=16; fields=[]
  for j in range(4):
   nb=L.u16(c,vals);vals+=2;fields.append(c[vals:vals+nb].decode('latin1'));vals+=nb
  nb=L.u32(c,vals);vals+=4;props=c[vals:vals+nb-5]
  assert c[vals+nb-5]==0 and L.u32(c,vals+nb-4)==(i+1 if i<count else 0)
  vals+=nb;data[i]=(fields,props)
 assert len(c)==vals
 first=d.index(b'ISIS CIRCUIT FILE');last=d.rindex(b'ISIS CIRCUIT FILE')
 h=d.rindex(b'OBJECT DATA');beg=d.index(b'OBJECT DATA')+12
 assert L.u32(d,first-4)==h+13
 assert L.u32(d,h+29)==first
 assert L.u32(d,h+52)==last
 assert d[last-1]==255
 a=h+60
 for i in range(L.u32(d,h+56)):
  nsub=L.u32(d,a);a+=4+nsub
  assert d[a-6:a]==b'.MDF\0\0' or d[a-6:a]==b'.mdf\0\0'
 assert L.u32(d,a)==20
 refs=defaultdict(list)
 def add(off,pos,name):
  if not off:return
  refs[off].append((pos,name))
 p=beg;tx=0
 while d[p]==32:
  assert L.u32(d,p+13)==L.u32(d,p+17)+8
  p+=13+L.u32(d,p+13)
  assert d[p-1]==0
  tx+=1
 os=L.find_records(d)
 assert len(os)==n==len(e)
 wireslist={}
 def wires_after(p,attached):
  while p<last-1 and d[p:p+32]==wires.TEMPLATE:
   w=wires.parse(d,p)
   pts=w['points']
   ends=refs[p]
   assert len(ends)==2,(p,ends)
   assert [a for a,b in ends]==[pts[0],pts[-1]],(p,pts,ends)
   assert pts[-1] in attached,(p,pts,attached)
   wireslist[p]=pts
   p+=w['len']
  return p
 for o in os:
  attached=set()
  assert o==p+1,(o,p)
  r=L.parse_record(d,o)
  k=o+r['tail_start']
  angle,mirror,idx=unpack_from('<hHI',d,k)

  pin_entry=e[idx-1]
  ref=pin_entry['ref'] or 'VT'
  assert L.u32(pin_entry['raw'],4)==2
  assert idx==L.u32(pin_entry['raw'],0)==L.u32(pin_entry['raw'],12)
  assert r['blocks'][0]['text']==pin_entry['ref']
  vi=L.u32(pin_entry['raw'],-8)
  if vi:
   fs,pr=data[vi]
   assert fs[:3]==[u['text']for u in r['blocks'][:3]]
   assert r['blocks'][3]['text'].encode('latin1')==pr
  else:assert ref=='VT' and d[k+12]==16
  props=r['blocks'][3]['text']
  if ref=='U1':
   assert r['dev']=='STM32F103C8' and '{PROGRAM=Build/Score16.hex}' in props and '{OSC=8MHz}' in props
  if ref=='VT':assert r['dev']=='$IVIRTUAL TERMINAL' and '{BAUDRATE=9600}' in props
  if ref=='LCD1':assert r['dev']=='OLED12864I2C' and '{MODFILE=OLED12864I2C}' in props
  if ref=='BZ1':assert r['dev']=='BUZZER' and '{MODFILE=BUZZER}' in props and '{VNOM=3.3V}' in props
  if ref.startswith('K') and not digital: assert r['dev']=='BUTTON' and '{STATE=0}' in props
  if ref.startswith('K') and digital:assert r['dev']=='LOGICTOGGLE' and '{STATE=0}' in props and '{PRIMITIVE=DIGITAL,RTDSTATE}' in props and b'Logic State Source (Momentary Action)' in d
  if ref.startswith('R'):
   assert r['blocks'][1]['text']==('470R' if ref=='R1' else ('4k7' if int(ref[1:])>10 else '10k'))
  db=bytes.fromhex(defblock.def_block(d,r['dev'])['raw'])
  bs=list(re.finditer(rb'\$PIN([A-Z]+)\0([^\0]+)\0',db))
  assert len(bs)==r['pins']==len(pin_entry['pins'])
  for ix,b in enumerate(bs):
   nm=b[2].decode('latin1')
   assert nm==pin_entry['pins'][ix][0]
   off=L.u32(d,k+17+4*ix)
   if not off:continue
   assert pin_entry['pins'][ix][1]!='*'
   x0,y0,theta,mode=unpack_from('<iihH',db,b.start()-12)
   dx,dy=tr(-100 if b[1]==b'SHORT' else -200,0,theta,mode)
   x1,y1=tr(x0/U+dx,y0/U+dy,angle,mirror)
   pos=(x1+r['origin'][0],y1+r['origin'][1])
   attached.add(pos)
   add(off,pos,ref+'.'+nm)
  p=wires_after(k+17+4*r['pins'],attached)
 term_n=0
 while d[p]==16:
  x,y=unpack_from('<ii',d,p+1)
  pos=p+15;kind=d[pos:pos+u16(d,p+13)]
  pos+=len(kind)
  assert kind in (b'$TERPOWER',b'$TERGROUND')
  p=pos+81+u32(d,pos+7)
  off=u32(d,p-4)
  add(off,(x/U,y/U+(100 if kind==b'$TERGROUND' else -100)),('GND' if kind==b'$TERGROUND' else '3V3'))
  term_n+=1
  p=wires_after(p,{refs[off][-1][0]})
 nets=[tuple(sorted(v[1] for v in refs[off])) for off in wireslist]
 nj=0
 while d[p]==1:
  typ,x,y,w0,w1,w2,w3=unpack_from('<Bii4I',d,p)
  junction=(x/U,y/U)
  assert p+25==w0<w1<w2 and not w3
  ws=(w0,w1,w2)
  assert all(len(refs[o])==1 for o in ws)
  nets.append(tuple(sorted(refs[o][0][1] for o in ws)))
  for off in ws:
   add(off,junction,'J'+str(nj))
  nj+=1
  p=wires_after(p+25,{junction})
 assert p==last-1 and set(wireslist)==set(refs)
 assert (n,count,term_n,nj,len(wireslist))==((17,16,11,2,31) if digital else (26,25,29,11,67))
 expected=[
  ('U1.BOOT0','GND'),('U1.NRST','3V3'),('U1.VBAT','3V3'),('U1.VDDA','3V3'),('U1.VSSA','GND'),
  ('U1.PC13_RTC','D1.K'),('R1.1','D1.A'),('R1.2','3V3'),
  ('U1.PA9','VT.RXD'),('U1.PA10','VT.TXD'),('U1.PB0','BZ1.1'),('BZ1.2','GND'),
  ('LCD1.VCC','3V3'),('LCD1.GND','GND'),('LCD1.SCL','U1.PB6','R11.1'),('LCD1.SDA','U1.PB7','R12.1'),
  ('R11.2','3V3'),('R12.2','3V3')]
 for k,pin in enumerate('PA15 PB10 PB11 PB12 PB13 PB14 PB15 PB1 PB5'.split(),1):
  if digital: expected.append((f'K{k}.Q0','U1.'+pin))
  else: expected.extend([(f'K{k}.2','U1.'+pin,f'R{k+1}.1'),(f'K{k}.1','3V3'),(f'R{k+1}.2','GND')])
 assert sorted(nets)==sorted(tuple(sorted(z)) for z in expected)
 for a,b in itertools.combinations(wireslist,2):
  pa=wireslist[a]; pb=wireslist[b]
  for p1,p2 in [(pa,pb),(pb,pa)]:
   for i,(xx,yy) in enumerate(p1):
    if (xx,yy) in p2:
     assert i==len(p1)-1 and p2[-1]==(xx,yy) and refs[a][1][1]==refs[b][1][1] and refs[a][1][1].startswith('J')
    for (x0,y0),(x1,y1) in zip(p2,p2[1:]):
     assert not (xx==x0==x1 and (yy-y0)*(yy-y1)<0 or yy==y0==y1 and (xx-x0)*(xx-x1)<0)
 print('PASS Proteus 9.1',path.name, n,'parts',term_n,'terminals',nj,'junctions',len(wireslist),'wires',len(nets),'nets')
 print('PASS K1..K9',('momentary digital drivers' if digital else 'normally open buttons and pull-downs'), 'OLED, USART1, buzzer, power, reset and PC13')
 for net in sorted(nets): print('  '+'  '.join(net))
def check_keil():
 path=base/'Keil'/'Score16.uvprojx'
 tree=ET.parse(path)
 ts=tree.findall('./Targets/Target')
 assert len(ts)==2
 for t,name,output in zip(ts,['Score16_Sim','Score16_Board'],['Score16','Score16_Board']):
  assert t.findtext('TargetName')==name
  assert t.findtext('.//Device')=='STM32F103C8' and t.findtext('uAC6')=='1'
  assert t.findtext('.//CreateHexFile')=='1' and t.findtext('.//OutputName')==output
  assert ('BOARD_HSE=1' in t.findtext('.//Cads/VariousControls/Define'))==name.endswith('Board')
  for f in t.iter('FilePath'):assert (path.parent/f.text.replace(chr(92),'/')).is_file()
  h=path.parent/t.findtext('.//OutputDirectory').replace(chr(92),'/')/(output+'.hex')
  mem={};upper=0;eof=False
  for line in h.read_text().splitlines():
   assert line.startswith(':') and not eof
   r=bytes.fromhex(line[1:])
   assert sum(r)%256==0 and r[0]+5==len(r)
   kind=r[3];addr=int.from_bytes(r[1:3],'big')
   if kind in (4,2):upper=int.from_bytes(r[4:6],'big')<<(16 if kind==4 else 4)
   if kind==0:
    for j,v in enumerate(r[4:-1]):mem[upper+addr+j]=v
   if kind==1:eof=True
  assert eof and min(mem)==0x08000000 and max(mem)<0x08010000
  sp,pc=unpack_from('<II',bytes(mem[0x8000000+k] for k in range(8)))
  assert 0x20000000<sp<=0x20005000 and pc&1 and pc-1 in mem
  print('PASS',name,'project paths, device, HEX, checksum, stack and reset vector',len(mem),'bytes')

if __name__=='__main__':
 check_keil()
 inspect_proj(base/'Score16_R4.pdsprj',True)
 inspect_proj(base/'Button_R4.pdsprj',False)
