"""saved calibration, keys, BOOT button, raw recording. usage: python3 checks.py <locked build> <build with the lock kept open>"""
import sys,os,re,struct,random,subprocess,fast
import faultlib as F
exe,exo=sys.argv[1],sys.argv[2]; bad=0
def ok(name,c,info=''):
    global bad; bad+=not c; print(('  ok   ' if c else '  FAIL ')+name,info)
e,p=fast.params('real',2); ev,cal,L=F.calib(exe,e,p,2,extra={'NVS_OUT':'/tmp/nv.bin'})
def rd(f):
    b=open(f,'rb').read(); d={}; i=0
    while i<len(b): k=struct.unpack('<I',b[i:i+4])[0]; n=b[i+4:i+4+k].decode(); v=struct.unpack('<I',b[i+4+k:i+8+k])[0]; d[n]=bytearray(b[i+8+k:i+8+k+v]); i+=8+k+v
    return d
def wr(f,d): open(f,'wb').write(b''.join(struct.pack('<I',len(k))+k.encode()+struct.pack('<I',len(v))+bytes(v) for k,v in d.items()))
d=rd('/tmp/nv.bin'); ok('calibration is saved','me' in d,f"{len(d['me'])} bytes")
drive=['Q3.6@12','C0.25@18.5','B@21','C0.25@24']
L,mv=F.run(exe,['P0:0.1@7']+drive+['Kh@27'],e,2,{'NVS_IN':'/tmp/nv.bin'})
ok('battery swap: short BOOT press skips calibration, saved one is used',any('using your saved' in l for _,l in L)); 
good=0
for s in range(1,11):
    e2,p2=fast.params('real',s); F.calib(exe,e2,p2,s,extra={'NVS_OUT':'/tmp/nv2.bin'}); L2,mv=F.run(exe,['P0:0.1@7']+drive+['Kh@27'],dict(e2,DWN='0'),s,{'NVS_IN':'/tmp/nv2.bin'}); good+=[c for _,c in mv]==['F','R','F']
ok('... and it unlocks and drives',good>=8,f'{good}/10 sessions with clench, blink, clench all right')
L,mv=F.run(exe,['P0:0.1@7','Kh@12'],e,2); ok('new board: BOOT cannot skip, calibration goes on',any('no saved calibration' in l for _,l in L) and any('BLINK now' in l for _,l in L))
r=random.Random(1); acc=0
for i in range(150):
    q={k:bytearray(v) for k,v in d.items()}; j=r.randrange(len(q['me'])); q['me'][j]^=1<<r.randrange(8); wr('/tmp/nx.bin',q)
    L,_=F.run(exe,['Kk@6','Kh@7'],e,2,{'NVS_IN':'/tmp/nx.bin'}); acc+=any('using your saved' in l for _,l in L)
ok('150 random single-bit errors in flash: none accepted',acc==0,f'{acc} accepted')
def fnv(b):
    h=2166136261
    for x in b: h=((h^x)*16777619)&0xffffffff
    return h
acc=0; n=(len(d['me'])-4)//4
for j in range(1,n):
    if j==13: continue                              # two yes/no flags, not a number
    q=bytearray(d['me']); q[4*j:4*j+4]=struct.pack('<f',float('nan')); q[-4:]=struct.pack('<I',fnv(q[:-4])); wr('/tmp/nx.bin',dict(d,me=q))
    L,_=F.run(exe,['Kk@6','Kh@7'],e,2,{'NVS_IN':'/tmp/nx.bin'}); a=any('using your saved' in l for _,l in L); acc+=a
    if a: print('     NaN accepted at word',j)
ok(f'NaN in each of the {n-2} values (with a correct checksum): none accepted',acc==0)
L,_=F.run(exe,['Kk@6']+[f'K-@{7+i*.2:.1f}' for i in range(4)]+['Kj@8','Kh@9'],e,2,{'NVS_IN':'/tmp/nv.bin','NVS_OUT':'/tmp/ng.bin'}); g=rd('/tmp/ng.bin')
ok('- and j are saved',struct.unpack('<I',g['bgain'])[0]==80 and struct.unpack('<I',g['jgain'])[0]==90)
# softer blinks with '-': must really count (F-07)
def soft(x,k):
    n=0
    for s in range(1,9):
        e2,p2=fast.params('real',s); e2=dict(e2,DWN='0'); ev2,c2,_=F.calib(x,e2,p2,s); t=c2+2
        L,mv=F.run(x,ev2+[f'K-@{t+i*.1:.1f}' for i in range(k)]+[f'Ko@{t+2:.1f}']+[f'b@{t+4+i*2.2:.2f}' for i in range(8)]+[f'Kh@{t+23:.1f}'],dict(e2,WEAK='0.40'),s); n+=sum(c in 'R<' for a,c in mv if a>t+3)
    return n
a,b=soft(exo,0),soft(exo,10); ok("very soft blinks (40 %): ignored normally, count after pressing '-' ten times",a<=6 and b>=50,f'{a}/64 -> {b}/64')
# raw recording over a slow serial port, then replay
raw=lambda L:[l for _,l in L if re.match(r'R\d+,\d+,\d+$',l)]
sch=['Kx@0.05','Kk@6','Ko@9','C0.25@11','B@14','C0.25@17','C0.25@17.4','B0.72@20.5','B0.72@20.7','C0.25@24','B@27','Kh@30']
L,mv=F.run(exo,sch,e,2,{'NVS_IN':'/tmp/nv.bin','TXRATE':'11520'}); R=raw(L); open('/tmp/rec.txt','w').write('\n'.join(R)+'\n')
L2,mv2=F.run(exo,['Kk@6','Ko@9','Kh@30'],{},2,{'NVS_IN':'/tmp/nv.bin','REPLAY':'/tmp/rec.txt'})
ok('recording at 115200 baud: nothing lost, replay gives the same moves',[c for _,c in mv]==[c for _,c in mv2] and len(mv)>=4,f"live {' '.join(c for _,c in mv)} | replay {' '.join(c for _,c in mv2)}")
L,mv=F.run(exo,sch,e,2,{'NVS_IN':'/tmp/nv.bin','TXRATE':'3000'}); R=raw(L); q=[int(l[1:].split(',')[0]) for l in R]; gaps=sum(((y-x)&4095)-1 for x,y in zip(q,q[1:])); m=sum(map(int,re.findall(r'(\d+) lines lost','\n'.join(l for _,l in L))))
ok('port far too slow: the loss is reported, and the sample numbers show exactly where',m>100 and abs(m-gaps)<=0.05*gaps+20,f'{m} lines reported lost, {gaps} missing sample numbers')
print('ALL OK' if not bad else f'{bad} FAILED')
