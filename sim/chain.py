"""whole chain: virtual you -> real sender -> lossy radio -> real car receiver -> wheels
first: g++ -std=gnu++17 -O2 -w -I ../firmware/NeuroX_Car_Receiver/host_test/stub ../firmware/NeuroX_Car_Receiver/host_test/chain.cpp -o /tmp/chain
then:  python3 chain.py ./sim_car 60"""
import fast,subprocess,os,json,sys
from collections import Counter
exe=sys.argv[1]; X={'B':'R','BB':'<','C':'F','CC':'>'}
for loss in (0,0.1,0.3):
    ok=n=same=tot=0; L=Counter()
    for s in range(1,int(sys.argv[2])+1):
        g=('real','full','exact')[s%3]; pf=f'/tmp/pk_{s}.txt'; e,p=fast.params(g,s)
        r=json.loads(subprocess.run([exe],env=dict(os.environ,**e,AGENT='1',SEED=str(s),LIFE_S='20',PKT_OUT=pf),capture_output=True,text=True,errors='replace').stdout.strip().split('\n')[-1])
        w=[l.split() for l in subprocess.run(['/tmp/chain',pf,str(loss)],capture_output=True,text=True).stdout.split('\n') if l]; w=[(float(a),b,int(c)) for a,b,c in w]
        sent=[];last='S'
        for l in open(pf):
            a,b,_=l.split()
            if b!=last and b!='S': sent.append((int(a)/1e6,b))
            last=b
        tot+=len(sent); same+=sum(any(abs(t-a)<.35 and b==c for t,c,_ in w) for a,b in sent); [L.update([round(d/20)*20]) for _,_,d in w]
        for i,(t,k,x,_) in enumerate(r['g']):
            tb=min(t+4,r['g'][i+1][0] if i+1<len(r['g']) else t+4); m=[c for a,c,_ in w if t<=a<tb+.3]; n+=1; ok+=bool(m) and m[0]==X[k]
    print(f'radio loss {int(loss*100)} %: {same}/{tot} sent moves reached the wheels | right move at the wheels {ok}/{n} = {100*ok/n:.1f} % | move lengths ms {dict(L.most_common(5))}')
