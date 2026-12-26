"""helpers for faults.py and checks.py"""
import sys,os,re,subprocess,random,statistics as S
from concurrent.futures import ThreadPoolExecutor
import fast
def run(x,ev,e,seed,extra={}):
    pf=f'/tmp/f_{os.getpid()}_{random.random()}.txt'
    o=subprocess.run([x],env=dict(os.environ,**e,SEED=str(seed),TSLOG='1',SCHED=','.join(ev),PKT_OUT=pf,**extra),capture_output=True,text=True,errors='replace').stdout.split('\n')
    L=[]
    for l in o:
        m=re.match(r'\s*([\d.]+)\| (.*)',l)
        if m: L.append((float(m[1]),m[2]))
    mv=[];last='S'
    for l in open(pf):
        a,b,_=l.split()
        if b!=last and b!='S': mv.append((int(a)/1e6,b))
        last=b
    os.remove(pf); return L,mv
def calib(x,e,p,seed,fault=(),extra={},end=110):
    ev=list(fault); done=set(); cd=p.get('_calCD',p['CD'])
    for _ in range(60):
        L,mv=run(x,ev+[f'Kh@{end}'],e,seed,extra); new=None
        for t,l in L:
            for k,f in (('[AUTO] BLINK',lambda t:f'B@{t+.4:.3f}'),('[AUTO] CLENCH',lambda t:f'C{cd:.3f}@{t+.4:.3f}'),('[AUTO] CLOSE',lambda t:f'Q3.2@{t+.4:.3f}')):
                if k in l and (k,round(t,2)) not in done: new=(k,round(t,2),f(t)); break
            if new: break
        if not new: break
        done.add(new[:2]); ev.append(new[2])
    d=[t for t,l in L if '[AUTO] done' in l]; return ev,(d[0] if d else None),L
def level(L):
    m=[re.search(r'your eye squeeze: (\d+) \(relaxed (\d+)\), unlock above (\d+)',l) for _,l in L]; m=[x for x in m if x]; return tuple(map(int,m[-1].groups())) if m else None
def pmap(f,xs):
    with ThreadPoolExecutor(2) as ex: return list(ex.map(f,xs))
