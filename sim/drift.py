"""something changes AFTER the calibration, while you drive: which gestures still work, and does the log say why not?
python3 drift.py <build with the lock kept open> [people: real|exact|everyone] [N] [only this word]"""
import sys,re,random
import fast
from faultlib import run,calib,pmap
x=sys.argv[1]; who=sys.argv[2] if len(sys.argv)>2 else 'real'; N=int(sys.argv[3]) if len(sys.argv)>3 else 12; only=sys.argv[4] if len(sys.argv)>4 else ''
KE={'C':'F','CC':'>','B':'R','BB':'<'}
CASES=[('nothing changes',{},None)]
CASES+=[(f'teeth pressed lightly together, {int(100*k)} % of a bite',{},('J',k)) for k in eval(__import__('os').environ.get('TONES','(.1,.2,.3,.4,.5)'))]
CASES+=[(f'frowning / eyebrows up, {int(100*k)} % of your eye squeeze',{},('q',k)) for k in (.2,.35,.5)]
CASES+=[(f'mains hum +{k}',{'DRM':str(k)},None) for k in (100,300,600)]
CASES+=[(f'gel gets dry: all signals x{k}',{'DRE':str(k),'DRJ':str(k)},None) for k in (.85,.7,.55)]
CASES+=[(f'pads settle: all signals x{k}',{'DRE':str(k),'DRJ':str(k)},None) for k in (1.2,1.5,2.0)]
CASES+=[(f'noise x{k}',{'DRN':str(k)},None) for k in (1.5,2,3)]
CASES+=[(f'slow swinging of the signal (walking), {k}',{'DRW':str(k)},None) for k in (100,300)]
print(f'{who}: right commands out of 100, and in brackets how many were ignored without a word'); print(f'   {"":58s}  clench  2 clenches   blink  2 blinks | unwanted')
for name,env,tone in CASES:
    if only not in name: continue
    def one(s):
        e,p=fast.params(who,s); ev,cal,_=calib(x,e,p,s,end=130); 
        if not cal: return None
        r=random.Random(s*77+3); pre=[f'b@{cal+1.5+i*1.1:.2f}' for i in range(7)]; t=cal+11; G=[]; a=t+9; cd=float(p['CD'])
        for _ in range(16):
            k=r.choice(('C','CC','B','BB')); G.append((a,k)); a+=3.4
        E=pre+[f'Ko@{t:.1f}']
        for a0,k in G:
            if k[0]=='C': E.append(f'C{cd:.3f}@{a0:.3f}'); E+= [f'C{cd:.3f}@{a0+cd+r.uniform(.15,.4):.3f}'] if k=='CC' else []
            else: E.append(f'B@{a0:.3f}'); E+= [f'B@{a0+r.uniform(.3,.5)*float(e.get("BT",1)):.3f}'] if k=='BB' else []
        if tone and tone[0]=='J': E.append(f"J{tone[1]*float(e.get('CE',200)):.0f}:{a-t:.0f}@{t+2:.1f}")
        E+=[f'b@{a0+r.uniform(1.7,2.0):.3f}' for a0,_ in G if r.random()<.6]
        ee=dict(e,DRT=f'{t+2:.1f}',**env)
        if tone and tone[0]=='q': ee['FQE']=str(tone[1]*float(e.get('SQE',300))); E.append(f'q{a-t:.0f}@{t+2:.1f}')
        L,mv=run(x,ev+E+[f'Kh@{a+1:.1f}'],ee,s); out=[]; used=0
        for a0,k in G:
            m=[c for q,c in mv if a0-.05<=q<a0+3.2]; ok=bool(m) and m[0]==KE[k]; used+=max(0,len(m)-1)
            quiet=not m and not any(a0-.1<=q<=a0+2.4 and re.match(r'\[(JAW|EYE|WARN|CMD)',l) for q,l in L); out.append((k,ok,quiet))
        return out,used
    R=[r for r in pmap(one,range(1,N+1)) if r]; line=''
    for k in ('C','CC','B','BB'):
        z=[o for r in R for o in r[0] if o[0]==k]; line+=f'{100*sum(o[1] for o in z)/max(1,len(z)):5.0f} ({100*sum(o[2] for o in z)/max(1,len(z)):3.0f})'
    print(f'   {name:58s} {line} | {sum(r[1] for r in R)}',flush=True)
