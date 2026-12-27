"""fourth review: do the two optional changes matter? usage: python3 review4.py <v14.3, lock kept open> <same with both changes, lock kept open>"""
import sys,re
import fast
from faultlib import run,pmap
A,B=sys.argv[1:3]; X={'C':'F','D':'>'}
def cal(x,e,p,seed,hook,end=110):                       # calibration by prompts; hook(number of the clench prompt, time) = faults for it
    ev=[]; done=set(); cd=p.get('_calCD',p['CD']); nc=0
    for _ in range(70):
        L,mv=run(x,ev+[f'Kh@{end}'],e,seed); new=None
        for t,l in L:
            for k in ('[AUTO] BLINK','[AUTO] CLENCH','[AUTO] CLOSE'):
                if k in l and (k,round(t,2)) not in done: new=(k,round(t,2),t); break
            if new: break
        if not new: break
        done.add(new[:2]); k,_,t=new
        if 'BLINK' in k: ev.append(f'B@{t+.4:.3f}')
        elif 'CLOSE' in k: ev.append(f'Q3.2@{t+.4:.3f}')
        else: nc+=1; ev+=[f'C{cd:.3f}@{t+.4:.3f}']+hook(nc,t)
    d=[t for t,l in L if '[AUTO] done' in l]; g=lambda k:[tuple(map(float,m.groups())) for m in (re.search(k,l) for _,l in L) if m]
    return ev,(d[0] if d else None),g(r'temples (\d+), forehead (\d+), (\d+) ms'),(g(r'starts at (\d+)') or [(0,)])[-1][0],sum('same again' in l for _,l in L)
def drive(x,ev,t,e,s):                                    # 12 clenches after it, how many drive forward
    T=[t+3+i*2.5 for i in range(12)]; L,mv=run(x,ev+[f'Ko@{t+1:.1f}']+[f'C0.25@{a:.2f}' for a in T]+[f'Kh@{t+36:.1f}'],e,s); return sum(any(a<=m<a+2 and c=='F' for m,c in mv) for a in T)
med=lambda v:sorted(v)[len(v)//2]
def one(s):
    e,p=fast.params('real',s); out=[]
    for x,h in ((A,lambda n,t:[]),(A,H),(B,H)):
        ev,c,b,on,re_=cal(x,e,p,s,h); out.append((med([i[1] for i in b]),med([i[0] for i in b]),on,re_,drive(x,ev,c,e,s)) if c else None)
    return out
for name,H in (('01 temple cut off at the first two bites, then the forehead at every bite',lambda n,t:[f'{"U" if n<=2 else "u"}0.02@{t+.5:.3f}']),):
    R=pmap(one,range(1,17)); print(name,flush=True); assert all(all(r) for r in R),R
    for i,nm in enumerate(('clean calibration','v14.3','with the optional changes')):
        print(f'   {nm:26s} forehead strength x{min(r[i][0]/r[0][0] for r in R):.2f}..x{max(r[i][0]/r[0][0] for r in R):.2f} | bite level x{min(r[i][2]/r[0][2] for r in R):.2f}..x{max(r[i][2]/r[0][2] for r in R):.2f} | bites asked again {sum(r[i][3] for r in R)/len(R):.1f} | clenches that drive {sum(r[i][4] for r in R)}/{12*len(R)}')
print('02 signal cut off right after the prompt (start moved in 1 ms steps, 10-45 ms), at every bite')
def two(q):
    s,ms=q; e,p=fast.params('real',s); r=[]
    for x in (A,B):
        ev,c,b,on,_=cal(x,e,p,s,lambda n,t:[f'u0.02@{t+ms/1000:.3f}']); r.append((b,on))
    return r[0]==r[1],max([abs(i[k]-j[k]) for i,j in zip(r[0][0],r[1][0]) for k in (0,1)] or [999]),r[0][1],r[1][1]
R=pmap(two,[(s,ms) for s in (1,2) for ms in range(10,46)]); print(f'   {len(R)} calibrations: {sum(r[0] for r in R)} give exactly the same numbers with and without the change, biggest difference {max(r[1] for r in R):.0f}, bite level differs in {sum(r[2]!=r[3] for r in R)}')
