"""something changes after the calibration: can you still unlock (4 tries each), and can a held bite unlock (must not)?  python3 unlockdrift.py <exe> <N>"""
import sys,re,fast
from faultlib import run,calib,pmap
x,N=sys.argv[1],int(sys.argv[2])
C=[('nothing changes',{},None)]+[(f'teeth together {int(100*k)} %',{},('J',k)) for k in (.1,.2,.3)]+[(f'frowning {int(100*k)} %',{},('q',k)) for k in (.1,.2,.35,.5)]+[(f"mains hum +{k}",{'DRM':str(k)},None) for k in (300,600)]+[(f'all signals x{k}',{'DRE':str(k),'DRJ':str(k),'_sq':k},None) for k in (.7,1.5)]+[(f'noise x{k}',{'DRN':str(k)},None) for k in (2,3)]
for nm,env,tone in C:
    def one(s):
        e,p=fast.params('real',s); ev,cal,_=calib(x,e,p,s); t=cal+5; en=dict(env); sq=en.pop('_sq',1); e2=dict(e,DRT=f'{cal+1:.1f}',**en); E=[]
        if tone and tone[0]=='J': E.append(f"J{tone[1]*float(e.get('CE',200)):.0f}:60@{cal+1:.1f}")
        if tone and tone[0]=='q': e2['FQE']=str(tone[1]*float(e.get('SQE',300))); E.append(f'q60@{cal+1:.1f}')
        U=[t+i*12 for i in range(4)]; L,_=run(x,ev+E+[f'Q3.6@{a:.1f}' for a in U]+[f'Kh@{t+48:.1f}'],e2,s); ok=sum(any('UNLOCKED' in l and a<q<a+5.5 for q,l in L) for a in U); fu=sum('UNLOCKED' in l and not any(a<q<a+5.5 for a in U) for q,l in L)
        B=[t+i*12 for i in range(4)]; L2,_=run(x,ev+E+[f'H4.5@{a:.1f}' for a in B]+[f'Kh@{t+48:.1f}'],e2,s); return ok,fu,sum('UNLOCKED' in l and q>cal for q,l in L2)
    R=pmap(one,range(1,N+1)); print(f'   {nm:26s} unlocks {sum(r[0] for r in R):3d}/{4*N}   by itself {sum(r[1] for r in R)}   held bite unlocks {sum(r[2] for r in R)}',flush=True)
