"""second review: the points that can be reproduced. usage: python3 review2.py <locked build> <build with the lock kept open>"""
import sys,re,statistics as S,random
import fast
from faultlib import run,calib,level,pmap
exe,exo=sys.argv[1],sys.argv[2]; N=10; seeds=range(1,N+1)
print('01 clipped moments all through both relax windows of the eye step')
def one(s):
    e,p=fast.params('real',s); ev,cal,L=calib(exe,e,p,s); t=[a for a,l in L if 'last step' in l][0]
    ev2,c2,L2=calib(exe,e,p,s,[f'u3.2@{t+1.9:.2f}',f'u3.2@{t+1.9+13.8:.2f}'],end=150); L3,_=run(exe,ev2+[f'Q3.6@{c2+3:.1f}',f'H4@{c2+12:.1f}',f'Kh@{c2+19:.1f}'],e,s)
    return level(L2),any('BITE AND HOLD' in l for _,l in L2),any('UNLOCKED' in l and a<c2+9 for a,l in L3),any('UNLOCKED' in l and a>c2+11 for a,l in L3)
R=pmap(one,seeds); print(f'   levels {sorted(set(str(r[0]) for r in R))[:3]} | eye unlock works {sum(r[2] for r in R)}/{N} | bite unlocks {sum(r[3] for r in R)}/{N} | switched to bite unlock {sum(r[1] for r in R)}/{N}')
print('02 clipped moments during the clench step: typical bite strength against a clean calibration')
def one(s):
    e,p=fast.params('real',s); ev,cal,L=calib(exe,e,p,s); f=lambda L:[float(re.search(r'your clench: (\d+)',l)[1]) for _,l in L if 'your clench: ' in l][-1]; a=f(L); t=[x for x,l in L if 'Now your jaw' in l][0]
    o=[]
    for k in 'Uu': ev2,c2,L2=calib(exe,e,p,s,[f'{k}0.3@{t+1.2+i*1.7:.2f}' for i in range(6)],end=150); o.append(f(L2)/a)
    return o
R=pmap(one,seeds); print(f'   temple clips: x{min(r[0] for r in R):.2f}..x{max(r[0] for r in R):.2f} | forehead clips: x{min(r[1] for r in R):.2f}..x{max(r[1] for r in R):.2f}')
print('   bites that throw the forehead signal off its end: do they still drive FORWARD?')
def one(s):
    e,p=fast.params('real',s); ev,cal,_=calib(exo,e,p,s); t=cal+2; L,mv=run(exo,ev+[f'Ko@{t:.1f}']+[x for i in range(8) for x in (f'C0.25@{t+3+i*2.5:.2f}',f'u0.15@{t+3.05+i*2.5:.2f}')]+[f'Kh@{t+25:.1f}'],e,s); return sum(c=='F' for a,c in mv if a>t)
print(f'   {sum(pmap(one,seeds))}/{8*N}')
print('NEW cable bumps while unlocked (clipped, 0.02-0.5 s): unwanted moves')
def one(s):
    e,p=fast.params('real',s); ev,cal,_=calib(exo,e,p,s); t=cal+2; r=[]
    for k in 'Uu': L,mv=run(exo,ev+[f'Ko@{t:.1f}']+[f'{k}{d}@{t+3+i*3:.2f}' for i,d in enumerate((.02,.05,.1,.2,.35,.5,.2,.35))]+[f'Kh@{t+28:.1f}'],e,s); r.append(sum(a>t for a,c in mv))
    return r
R=pmap(one,seeds); print(f'   temple cable {sum(r[0] for r in R)}/{8*N} | forehead cable {sum(r[1] for r in R)}/{8*N}')
print('NEW your bites when the temple signal sits near the end of its range (offset 1715 is your recording)')
for off in (1715,900,700,500):
    def one(s):
        e,p=fast.params('real',s); e=dict(e,HOFF=str(off)); r=fast.one(exe,'real',s,{'HOFF':str(off),'LIFE_S':'0'}); c=[x for x in r['g'] if x[1][0]=='C']; return sum(x[2][:1]=={'C':'F','CC':'>'}[x[1]] for x in c),len(c),r['calgood']
    R=pmap(one,range(1,21)); print(f'   offset {off:4d}: {sum(a for a,b,c in R)}/{sum(b for a,b,c in R)} clench commands right, calibrated {sum(c for a,b,c in R)}/20')
print('NEW cable jerks that do not reach the limit (size 300-1800), unwanted moves')
def one(s):
    e,p=fast.params('real',s); ev,cal,_=calib(exo,e,p,s); t=cal+2; r=[]
    for k in 'nN': L,mv=run(exo,ev+[f'Ko@{t:.1f}']+[f'{k}{d}@{t+3+i*3:.2f}' for i,d in enumerate((300,600,1000,1800,-300,-600,-1000,-1800))]+[f'Kh@{t+28:.1f}'],e,s); r.append([sum(t+3+i*3<=a<t+6+i*3 for a,c in mv) for i in range(8)])
    return r
R=pmap(one,seeds); print('   temple: jump 300/600/1000/1800, swing 300/600/1000/1800:',[sum(r[0][i] for r in R) for i in range(8)],f'of {N} each'); print('   forehead:                                               ',[sum(r[1][i] for r in R) for i in range(8)])
print('05 calibrate again in the middle of a calibration, then skip: is the saved calibration back?')
def one(s):
    e,p=fast.params('real',s); nv=f'/tmp/r2_{s}.bin'; calib(exe,e,p,s,extra={'NVS_OUT':nv}); g=lambda ev: [l for a,l in run(exe,ev,e,s,{'NVS_IN':nv})[0] if '[STAT]' in l and a>18][0].split('jaw')[1].split('forehead')[0].split('/')[1].strip()
    return g(['Kk@6','Kh@20']),g(['Ka@14','Kk@17','Kh@20'])
R=pmap(one,seeds); print(f'   same clench level as saved: {sum(a==b for a,b in R)}/{N} (saved -> after: {R[0][0]} -> {R[0][1]})')
print('08 glitch that hovers around the bite level: which message, and do clenches work afterwards?')
def one(s):
    e,p=fast.params('real',s); ev,cal,_=calib(exo,e,p,s); t=cal+2; L,mv=run(exo,ev+[f'Ko@{t:.1f}']+[f'G7@{t+2:.1f}',f'g7@{t+2:.1f}']+[f'C0.25@{t+12+i*2.5:.2f}' for i in range(6)]+[f'Kh@{t+29:.1f}'],e,s); return [re.search(r'the (\w+) signal stays',l)[1] for a,l in L if 'stays high' in l],sum(c=='F' and a>t+11 for a,c in mv)
R=pmap(one,seeds); print('  ',sorted(set(x for r in R for x in r[0])),f'{sum(r[1] for r in R)}/{6*N}')
print('12 board on for 24.9 days without a clipped sample, and the 49.7-day clock overflow in the middle of driving')
def one(a):
    s,t0=a; e,p=fast.params('real',s); r=fast.one(exe,'real',s,{'T0MS':'4224967','TJUMP':str(t0),'LIFE_S':'0'}); return r['ok'],r['n']
for nm,t0 in (('normal',0),('on for 10 days',201),('24.9 days pass at 70 s',499),('49.7-day overflow at 70 s',999)):
    R=pmap(one,[(s,t0) for s in range(1,31)]); print(f'   {nm:25s} {sum(a for a,b in R)}/{sum(b for a,b in R)} commands right')
