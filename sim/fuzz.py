"""chaos: random gestures, keys, button presses, cables, pads, glitches, slow serial, tense jaw, frowns, mains hum, swapped electrodes and
signals that change on the way, at random times, with memory and overflow checks.
build first:  g++ -std=gnu++17 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -w -I. -include Arduino.h harness7.cpp fw_NAME.cpp -o sim_asan      (fw_NAME.cpp comes from build.sh)
usage: python3 fuzz.py ./sim_asan 200"""
import sys,os,re,random
import fast
from faultlib import run,pmap
exe=sys.argv[1]; N=int(sys.argv[2]); import subprocess
def one(s):
    r=random.Random(s*7+1); g=r.choice(('real','full','exact','tired','sweaty','everyone')); e,p=fast.params(g,s); ev=[]; t=r.uniform(.05,3); T=r.choice((60,120,200))
    calm=r.random()<.4
    while t<T:
        k=r.random()
        if k<.45: ev.append(r.choice(['B','b','B0.7','C0.25','C0.7','Q3.5','Q1.0','q1.0','T2','W4','Y4','M2','X0.5','H4','E-300','h300','S3'])+f'@{t:.3f}')
        elif k<.62: ev.append(r.choice(['O','o','G','g','u','U'])+f'{r.choice((.02,.1,.5,3,12)):g}@{t:.3f}')
        elif k<.68: ev.append(r.choice('nN')+f'{r.choice((-1500,-500,300,900,2500))}@{t:.3f}')
        elif k<.80: ev.append(f'P0:{r.choice((.01,.05,.2,1.0,1.7,3)):g}@{t:.3f}')
        else: ev.append('K'+r.choice('akofblrs[]+-jJ0pxhhH?zZ')+f'@{t:.3f}')
        t+=r.expovariate(1/ (2.0 if calm else .5))
    x={'OFFM':str(r.randrange(4)),'TXRATE':str(r.choice((0,11520,3000,200))),'NVS_OUT':f'/tmp/fz{s%4}.bin'}
    if r.random()<.5 and os.path.exists(f'/tmp/fz{s%4}.bin'): x['NVS_IN']=f'/tmp/fz{s%4}.bin'
    r2=random.Random(s*13+5)                         # (own dice: older chaos sessions stay the same)
    if r2.random()<.5: ev+=[f'J{r2.choice((30,80,200))}:{r2.choice((3,10,25))}@{r2.uniform(5,T):.2f}' for _ in range(r2.randrange(1,5))]
    if r2.random()<.4: x['FQE']=str(r2.choice((40,100,250))); ev+=[f'q{r2.choice((4,12,30))}@{r2.uniform(5,T):.2f}' for _ in range(r2.randrange(1,4))]
    if r2.random()<.3: x.update(MAINS=str(r2.choice((200,600,1500))),HUMF=str(r2.choice((49.7,50,50.2))),HUM3='0.1')
    if r2.random()<.3: x['FLIPV']='1'
    if r2.random()<.5: x.update(DRT=str(r2.uniform(5,T)),DRE=str(r2.choice((.4,.7,1.5,3))),DRJ=str(r2.choice((.4,.7,1.5,3))),DRN=str(r2.choice((1,2,4))),DRM=str(r2.choice((0,300,900))),DRW=str(r2.choice((0,100,400))))
    if r.random()<.3: x.update(T0MS='4224967',TJUMP=str(r.choice((499,999))))
    pf=f'/tmp/fz_{s}.txt'; q=subprocess.run([exe],env={**os.environ,**e,**x,'SEED':str(s),'TSLOG':'1','SCHED':','.join(ev+[f'Kh@{T+1}']),'PKT_OUT':pf},capture_output=True,text=True,errors='replace')
    P=[(int(l.split()[0])/1e6,l.split()[1]) for l in open(pf)]; os.remove(pf); bad=[]
    if q.returncode or 'runtime error' in q.stderr or 'Sanitizer' in q.stderr: bad.append('CRASH '+q.stderr[:300].replace('\n',' '))
    st='S';t0=0; gaps=[b[0]-a[0] for a,b in zip(P,P[1:])]
    if gaps and max(gaps)>.12: bad.append(f'silent for {max(gaps):.2f} s')
    for a,c in P:
        if c!=st:
            if st!='S' and a-t0>1.06: bad.append(f'move {st} lasted {a-t0:.2f} s')
            if st!='S' and c!='S': bad.append(f'{st}->{c} without stop')
            st=c;t0=a
    # a move must have a reason: unlocked, or a test key just before
    lock='LOCKED'; keys=[float(z.split('@')[1]) for z in ev if z[0]=='K' and z[1] in 'fblrFBLR']; L=[]
    for l in q.stdout.split('\n'):
        m=re.match(r'\s*([\d.]+)\| (.*)',l)
        if m and '[LOCK] ACTIVE' in m[2]: L.append((float(m[1]),1))
        if m and '[LOCK] LOCKED' in m[2]: L.append((float(m[1]),0))
    if x['TXRATE']=='0':
        st='S'
        for a,c in P:
            if c!=st and c!='S':
                on=[v for u,v in L if u<=a-.0]; 
                if not (on and on[-1]) and not any(-.01<=a-z<.1 for z in keys): bad.append(f'move {c} at {a:.2f} while locked')
            st=c
    return s,bad,sum(1 for a,b in zip(P,P[1:]) if a[1]=='S' and b[1]!='S')
S0=int(os.environ.get("FUZZ0","1")); R=pmap(one,range(S0,S0+N)); B=[(s,b) for s,b,_ in R if b]; print(f'{N} chaos sessions, {sum(n for _,_,n in R)} moves: {len(B)} with a problem'); [print('  ',s,b[:3]) for s,b in B[:12]]
