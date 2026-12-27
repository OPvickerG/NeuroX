"""third review. usage: python3 review3.py <locked build> <build with the lock kept open>"""
import sys,re,random,os
import fast
from faultlib import run,calib,pmap
exe,exo=sys.argv[1],sys.argv[2]; N=12; seeds=range(1,N+1)
print('01 no command at all, only: a soft blink / a cable jerk / nothing, cut by a clipped moment at its peak. Unwanted moves')
for nm,mk in (('soft blink + clip',lambda r,x:[f'b@{x:.3f}',f'u0.006@{x+r.uniform(.05,.12):.3f}']),
              ('cable jerk + clip',lambda r,x:[f'N{r.choice((600,900,1500))}@{x:.3f}',f'u0.006@{x+r.uniform(.01,.08):.3f}']),
              ('firm blink + clip (blink is spoiled, so nothing should come)',lambda r,x:[f'B@{x:.3f}',f'u0.006@{x+r.uniform(.05,.12):.3f}']),
              ('clip alone',lambda r,x:[f'u0.006@{x:.3f}']),
              ('temple pad off and on, soft blink before the mute ends',lambda r,x:[f'O0.6@{x:.3f}',f'b@{x+.75:.3f}'])):
    def one(s):
        e,p=fast.params('real',s); e=dict(e,CLIPW='0.006'); ev,cal,_=calib(exo,e,p,s); r=random.Random(s); t=cal+2; X=[t+3+i*3 for i in range(10)]
        L,mv=run(exo,ev+[f'Ko@{t:.1f}']+[f'Ko@{x+1.6:.2f}' for x in X if 'temple' in nm]+[z for x in X for z in mk(r,x)]+[f'Kh@{t+34:.1f}'],e,s); return sum(a>t+2.5 for a,c in mv)
    R=pmap(one,seeds); print(f'   {nm:62s} {sum(R):3d} of {10*N}')
print('   and a real blink soon after the mute (0.8 s after the clip) still counts:')
def one(s):
    e,p=fast.params('real',s); e=dict(e,DWN='0',CLIPW='0.006'); ev,cal,_=calib(exo,e,p,s); t=cal+2; X=[t+3+i*4 for i in range(8)]
    L,mv=run(exo,ev+[f'Ko@{t:.1f}']+[z for x in X for z in (f'u0.006@{x:.3f}',f'B@{x+.8:.3f}')]+[f'Kh@{t+36:.1f}'],e,s); return sum(any(x+.8<=a<x+3 and c=='R' for a,c in mv) for x in X)
R=pmap(one,seeds); print(f'   {sum(R)} of {8*N}')
print('02 forehead signal clipped at every calibration bite: strength, and can a bite unlock afterwards?')
def one(s):
    e,p=fast.params('real',s); base,cal,L=calib(exe,e,p,s); f=lambda L,k:[float(re.search(k,l)[1]) for _,l in L if re.search(k,l)]; a=f(L,r'forehead ([\d.]+), [\d.]+ ms'); t=[x for x,l in L if 'Now your jaw' in l][0]
    ev,c2,L2=calib(exe,e,p,s,[f'u0.25@{t+1.45+i*1.45:.2f}' for i in range(14)],end=170); b=f(L2,r'forehead ([\d.]+), [\d.]+ ms')
    L3,_=run(exe,ev+[f'Q3.6@{c2+3:.1f}',f'B@{c2+11.8:.2f}',f'H4.5@{c2+12:.1f}',f'Kh@{c2+19:.1f}'],e,s); m=lambda v:sorted(v)[len(v)//2]
    return m(b)/m(a),any('UNLOCKED' in l and x<c2+9 for x,l in L3),any('UNLOCKED' in l and x>c2+11 for x,l in L3),c2-cal
R=pmap(one,seeds); print(f'   forehead part x{min(r[0] for r in R):.2f}..x{max(r[0] for r in R):.2f} | eyes unlock {sum(r[1] for r in R)}/{N} | bite unlocks {sum(r[2] for r in R)}/{N} | calibration longer by {max(r[3] for r in R):.0f} s at most')
print('03 clench read from the FOREHEAD, temple pad comes off while you still hold the unlock squeeze, back on after 3 s')
def one(s):
    e,p=fast.params('real',s); e=dict(e,CV='1.6',BE='25',CE='150'); e['HN']='70'; ev,cal,L=calib(exe,e,p,s,end=140)
    if not cal or not any('on forehead' in l for _,l in L): return None
    L2,_=run(exe,ev+[f'Q12@{cal+3:.1f}',f'Kh@{cal+18:.1f}'],e,s); u=[x for x,l in L2 if 'UNLOCKED' in l]
    if not u: return None
    L3,_=run(exe,ev+[f'Q12@{cal+3:.1f}',f'O3@{u[0]+.1:.2f}',f'Kh@{cal+18:.1f}'],e,s); act=[x for x,l in L3 if '[LOCK] ACTIVE' in l and x>u[0]]
    if not any('temple electrode is off - press' in l or 'TEMPLE electrode loose or off - STOP' in l for _,l in L3): return None      # this calibration does not use the temples for unlocking
    return bool(act) and act[0]<cal+15, any('not needed' in l for _,l in L3)
R=[r for r in pmap(one,range(1,25)) if r]; print(f'   opens while the eyes are still squeezed: {sum(r[0] for r in R)}/{len(R)} | says "not needed" although it is: {sum(r[1] for r in R)}/{len(R)}')
print('04 flash cannot be written: what does it say?')
e,p=fast.params('real',2); ev,cal,L=calib(exe,e,p,2,extra={'NVS_FAIL':'1'}); print('  ',[l for _,l in L if 'result' in l or 'could not be saved' in l])
print('05 skip calibration on a new board, very hard blinks (about 3 x yours)')
e=dict(e,DWN='0',BA='950'); L,mv=run(exo,['Kk@6','Ko@9']+[f'B@{12+i*3}' for i in range(5)]+['Kh@30'],e,2); print(f'   {len(mv)} of 5 count |',[l[:90] for _,l in L if 'too big' in l][:1])
print('06 a short spike every 0.5 s during the blink step of calibration')
def one(s):
    e,p=fast.params('real',s); ev,cal,L=calib(exe,dict(e,CLIPW='0.006'),p,s,[f'u0.006@{8+i*.5:.2f}' for i in range(120)],end=160); a=[x for x,l in L if 'BLINK now' in l]; return a[1]-a[0] if len(a)>1 else 999,cal or 999,[l for _,l in L if 'spikes' in l][:1]
R=pmap(one,range(1,7)); print(f'   next prompt after {max(r[0] for r in R):.0f} s, calibration done at {max(r[1] for r in R):.0f} s (spikes stop at 68 s) | {R[0][2]}')
