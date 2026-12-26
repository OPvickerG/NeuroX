"""fast.py <exe> <groups comma list> <N> : one pass per session, the person reacts live.
groups: real full exact days tired sweaty rushed everyone"""
import sys, os, json, subprocess, statistics as S
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import everyone as E
_person=E.person
import me, me_full
def params(g, seed):
    if g in ('real','full'): p=me_full.you(seed,g); st=1
    elif g=='everyone': p=_person(seed); st=0
    else: p=me.you(seed,g); st=0
    e={k:f'{v:.5g}' for k,v in p.items() if not k.startswith('_')}
    e.update(A_react=p['_react'],A_ready=p['_ready'],A_p0=p['_pause'][0],A_p1=p['_pause'][1],A_sqz=p['_sqz'],A_blink=p['_blinkrate'],A_style=st,A_slow=p.get('_slow',0),A_calcd=p.get('_calCD',p['CD']),A_inv=''.join(p['_inv']))
    if g in('everyone',): lo,hi=(.3,.55); 
    if not st:
        d=p['_dgap']; c=p['_cgap']; e.update(A_d0=d,A_d1=d+1e-4,A_c0=c,A_c1=c+1e-4)
    return {k:str(v) for k,v in e.items()},p
def one(exe,g,seed,extra={}):
    e,p=params(g,seed); e.update(extra); env=dict(os.environ,**e,AGENT='1',SEED=str(seed))
    o=subprocess.run([exe],env=env,capture_output=True,text=True,errors='replace').stdout.strip().split('\n')[-1]
    try: r=json.loads(o)
    except Exception: r=dict(n=0,g=[],ok=0,wrongmove=0,unl_fail=1,tries=1,relock=0,life_unl=0,life_mv=0,cal=0,calgood=0,crash=1)
    r['seed']=seed; r['group']=p['_group']; return r
def group(exe,g,N,s0=1,extra={}):
    with ThreadPoolExecutor(2) as ex: return list(ex.map(lambda s:one(exe,g,s,extra),range(s0,s0+N)))
def summ(R):
    n=sum(r['n'] for r in R); w=Counter(f"{k}->{(x[0] if x else 'none')}" for r in R for _,k,x,_ in r['g'] if not x or x[0]!={'B':'R','BB':'<','C':'F','CC':'>'}[k])
    lat={k:round(S.median([l for r in R for _,kk,x,l in r['g'] if kk==k and l>0] or [0]),2) for k in('C','CC','B','BB')}
    return dict(pct=round(100*sum(r['ok'] for r in R)/max(1,n),1),n=n,extra=sum(max(0,len(x)-1) for r in R for _,k,x,_ in r['g']),unl=f"{sum(r['unl_fail'] for r in R)}/{sum(r['tries'] for r in R)}",relock=sum(r['relock'] for r in R),falseunl=sum(r['life_unl'] for r in R),lockmv=sum(r['life_mv'] for r in R),cal2=sum(r['cal']>1 for r in R),calbad=sum(not r['calgood'] for r in R),wrong=dict(w.most_common(8)),lat=lat)
if __name__=='__main__':
    exe,gs,N=sys.argv[1],sys.argv[2].split(','),int(sys.argv[3]); s0=int(os.environ.get('SEED0','1'))
    for g in gs:
        R=group(exe,g,N,s0); print(g,json.dumps(summ(R)),flush=True)
        if os.environ.get('WORST'): print('   worst',sorted((round(100*r['ok']/max(1,r['n'])),r['seed'],r['group'][:20]) for r in R)[:12])
        if g=='everyone':
            for k in dict(E.GROUPS): x=[r for r in R if r['group']==k]; print('     %-34s %d people %.0f %%'%(k,len(x),100*sum(r['ok'] for r in x)/max(1,sum(r['n'] for r in x)))) if x else 0
