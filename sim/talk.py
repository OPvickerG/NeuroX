"""UNLOCKED and talking / chewing / looking around (the lock is switched off for this test): unwanted moves per minute
build the firmware with RELOCK_MS = 900000000 first, then: python3 talk.py ./sim_nolock real 12"""
import sys,os,re,random,subprocess,fast
import everyone as E
from concurrent.futures import ThreadPoolExecutor
exe=sys.argv[1]; scen=sys.argv[2]; N=int(sys.argv[3])
def one(a):
    kind,s=a; e,p=fast.params(scen,s); r=random.Random(s*31+7)
    base=dict(os.environ,**e,SEED=str(s),TSLOG='1',LOCKOFF='1'); ev=[]; done=set(); cal=None
    # calibrate (closed loop), then unlock with key o
    for _ in range(40):
        o=subprocess.run([exe],env=dict(base,SCHED=','.join(ev+['Kh@75'])),capture_output=True,text=True,errors='replace').stdout.split('\n'); new=None
        for l in o:
            m=re.match(r'\s*([\d.]+)\| (.*)',l)
            if not m: continue
            t=float(m[1])
            for k,f in (('[AUTO] BLINK',lambda t:f'B@{t+.4:.2f}'),('[AUTO] CLENCH',lambda t:f"C{p.get('_calCD',p['CD']):.3f}@{t+.4:.2f}"),('[AUTO] CLOSE',lambda t:f'Q3.2@{t+.4:.2f}')):
                if k in m[2] and (k,round(t,2)) not in done: new=(k,round(t,2),f(t)); break
            if '[AUTO] done' in m[2]: cal=t
            if new: break
        if not new: break
        done.add(new[:2]); ev.append(new[2])
    t=cal+2; ev.append(f'Ko@{t:.1f}'); t0=t+1; t=t0
    while t<t0+60:
        if kind=='talk': d=r.uniform(1.5,6); ev.append(f'S{d:.1f}@{t:.2f}'); t+=d+r.uniform(.3,1.5)
        if kind=='chew': d=r.uniform(5,12); ev.append(f'W{d:.1f}@{t:.2f}'); t+=d+r.uniform(1,3)
        if kind=='look': ev.append(f"{r.choice('Eh')}{r.choice((-300,-150,150,300))}@{t:.2f}"); t+=r.uniform(1.5,3)
        if kind=='blink': ev.append(f'b@{t:.2f}'); t+=max(.4,r.expovariate(.25))
        if kind=='yawn': d=r.uniform(3,6); ev.append(f'Y{d:.1f}@{t:.2f}'); t+=d+2
    pf=f'/tmp/tk_{kind}_{s}_{os.getpid()}.txt'
    subprocess.run([exe],env=dict(base,SCHED=','.join(ev+[f'Kh@{t0+61:.1f}']),PKT_OUT=pf),capture_output=True)
    pk=[(int(l.split()[0])/1e6,l.split()[1]) for l in open(pf)]; os.remove(pf); return kind,len(E.moves(pk,t0))
with ThreadPoolExecutor(2) as ex: R=list(ex.map(one,[(k,s) for k in('talk','chew','look','blink','yawn') for s in range(1,N+1)]))
print(exe,scen,{k:round(sum(n for a,n in R if a==k)/N,2) for k in('talk','chew','look','blink','yawn')},'unwanted moves per minute')
