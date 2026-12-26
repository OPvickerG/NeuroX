"""pads falling off, glitches, calibration with a slipping pad.
usage: python3 faults.py <sim build> <sim build with RELOCK_MS = 900000000> [sessions]"""
import sys,random,statistics as S
import fast
from faultlib import run,calib,level,pmap
exe,exo=sys.argv[1],sys.argv[2]; RELOCKS='140' not in exo;   # 14.0 kept driving, 14.1 stops and locks (key o opens it again)
N=int(sys.argv[3]) if len(sys.argv)>3 else 12
seeds=range(1,N+1)
print('== 1 temple pad falls off while unlocked; you squint, frown and blink. Wrong FORWARD / RIGHT moves')
for m,nm in ((0,'stuck high'),(1,'stuck low'),(2,'mains hum'),(3,'floating')):
    def one(s):
        e,p=fast.params('real',s); ev,cal,_=calib(exo,e,p,s); t=cal+2; ev=ev+[f'Ko@{t:.1f}',f'O20@{t+2:.1f}']; r=random.Random(s); x=t+3
        while x<t+21: ev.append(r.choice([f'Q{r.uniform(.3,1.2):.2f}',f'q{r.uniform(.4,1.5):.2f}','B','b'])+f'@{x:.2f}'); x+=r.uniform(1.2,2.2)
        if RELOCKS and m!=3: ev.append(f'Ko@{t+25:.1f}')
        for i,c in enumerate(('C','C','C','C')): ev.append(f'C{p["CD"]:.3f}@{t+27.5+i*3:.2f}')
        L,mv=run(exo,ev+[f'Kh@{t+42:.1f}'],e,s,{'OFFM':str(m)}); return sum(c in 'F>' and t+2<=a<t+22.5 for a,c in mv),sum(c=='F' and a>t+26.5 for a,c in mv)
    R=pmap(one,seeds); print(f'   {nm:11s} wrong moves {sum(a for a,b in R)} in {N*20} s | after the pad is back: {sum(b for a,b in R)}/{4*N} clenches work')
print('== 2 pad slips during the eye-squeeze calibration (2 s). Unlock level compared with a clean calibration')
for k,nm,w,wn in (('O','temple',.8,'squeezing'),('o','forehead',.8,'squeezing'),('O','temple',-2.3,'relaxing'),('o','forehead',-2.3,'relaxing')):
    for m in (0,2):
        def one(s):
            e,p=fast.params('real',s); ev,cal,L=calib(exe,e,p,s); c=level(L); t=[a for a,l in L if '[AUTO] CLOSE' in l][0]
            ev2,cal2,L2=calib(exe,e,p,s,[f'{k}2@{t+w:.2f}'],{'OFFM':str(m)},150)
            if not cal2: return c,None,0
            r=0; u=cal2+3; L3,_=run(exe,ev2+[f'Q3.6@{u:.1f}',f'H4@{u+9:.1f}',f'Kh@{u+16:.1f}'],e,s,{'OFFM':str(m)}); a=any('UNLOCKED' in l and u<t<u+6 for t,l in L3); b=any('UNLOCKED' in l and t>u+8.5 for t,l in L3); return c,level(L2),(a,b)
        R=pmap(one,seeds); print(f'   {nm:8s} while {wn:9s} {"stuck high" if m==0 else "hum":10s} unlock works {sum(bool(r[2]) and r[2][0] for r in R)}/{N} | a 4 s BITE unlocks (must be 0): {sum(bool(r[2]) and r[2][1] for r in R)} | squeeze/relaxed/level clean {R[0][0]} -> {R[0][1]}')
print('== 3 electrical glitch on the temples for 7 s: how long until clenches work again?')
def one(s):
    e,p=fast.params('real',s); ev,cal,_=calib(exo,e,p,s); t=cal+2; ev=ev+[f'Ko@{t:.1f}',f'G7@{t+2:.1f}']+[f'C{p["CD"]:.3f}@{t+10+i*2.5:.2f}' for i in range(40)]
    L,mv=run(exo,ev+[f'Kh@{t+112:.1f}'],e,s); f=[a for a,c in mv if c=='F' and a>t+9]; return (f[0]-(t+9) if f else 103),len(f)
R=pmap(one,seeds); print(f'   first FORWARD after {S.median(a for a,b in R):.0f} s (worst {max(a for a,b in R):.0f} s), {sum(b for a,b in R)}/{40*N} clenches worked')

print('== 4 temple pad off, LOCKED: can a held bite unlock the car? (must be 0)')
for m,nm in ((0,'stuck high'),(2,'mains hum'),(3,'floating')):
    def one(s):
        e,p=fast.params('real',s); ev,cal,_=calib(exe,e,p,s); t=cal+2; ev=ev+[f'O40@{t:.1f}']+[x for i in range(4) for x in (f'B@{t+3+i*8-.25:.2f}',f'H4.5@{t+3+i*8:.2f}')]
        L,_=run(exe,ev+[f'Kh@{t+38:.1f}'],e,s,{'OFFM':str(m)}); return sum('UNLOCKED' in l and a>t for a,l in L)
    print(f'   {nm:11s} {sum(pmap(one,seeds))} unlocks in {4*N} tries')
print('== 5 electrode off at power-on for 25 s, then on: calibration still good?')
def one(s):
    e,p=fast.params('real',s); ev,cal,L=calib(exe,e,p,s,[f'{"Oo"[s%2]}25@0.5'],{'OFFM':str((0,2)[s//2%2])},150); return cal is not None and any('calibrated for you (saved)' in l for _,l in L),any('waiting' in l for _,l in L)
R=pmap(one,seeds); print(f'   good calibration {sum(a for a,b in R)}/{N}, told you to press the electrode on {sum(b for a,b in R)}/{N}')
