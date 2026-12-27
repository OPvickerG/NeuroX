"""both real sketches together, radio both ways (built with pair.sh, S3 sketch with RELOCK_MS = 900000000): python3 pair.py <pair program> <simulator of the same S3 sketch>"""
import sys,re,os,subprocess,fast
from faultlib import calib
x=sys.argv[1]; bad=0
def chk(ok,t):
    global bad; bad+=not ok; print('  ok  ' if ok else '  BAD ',t,flush=True)
def go(ev,e,s,**k):
    o=subprocess.run([x],env=dict(os.environ,**e,SEED=str(s),TSLOG='1',SCHED=','.join(ev),RGB='1',**k),capture_output=True,text=True,errors='replace').stdout
    return [(float(a),b) for a,b in re.findall(r'^\s*([\d.]+)\| (.*)$',o,re.M)]
def between(L,a,b,p): return [l for t,l in L if a<=t<b and re.search(p,l)]
def blinking(L,a,b): return len(between(L,a,b,r'LIGHT 0 0 0'))
W={'C':'F','CC':'>','B':'R','BB':'<'}
def drive(t,cd,n=12):       # n gestures, 3.2 s apart
    G=[(t+i*3.2,('C','CC','B','BB')[i%4]) for i in range(n)]; E=[]
    for a,k in G: E+= [f'C{cd:.3f}@{a:.2f}',f'C{cd:.3f}@{a+cd+.25:.2f}'][:len(k)] if k[0]=='C' else [f'B@{a:.2f}',f'B@{a+.4:.2f}'][:len(k)]
    return G,E
def wheels(L,G): return sum(bool([1 for t,l in L if a<t<a+3 and l.startswith('WHEELS '+W[k])]) for a,k in G)
e,p=fast.params('exact',3); ev,cal,_=calib(sys.argv[2],e,p,3); cd=float(p['CD']); t=cal+3; end=lambda a:[f'Kh@{a:.1f}']
# built with RELOCK_MS = 900000000: key o opens the lock once, this test is about the radio
def openlock(G): return [f'Ko@{G[0][0]-1.5:.2f}']
G,E=drive(t+2,cd)
print('1 S3 and car on, nothing else'); L=go(ev+E+openlock(G)+end(t+42),e,3)
s=between(L,t,t+40,r'\[STAT\]'); chk(all('car OK, 0 % lost' in l for l in s),f'[STAT] always says "car OK, 0 % lost" ({len(s)} lines)'); chk(blinking(L,cal+1,t+40)==0,'light never blinks'); w=wheels(L,G); chk(w>=11,f'{w}/12 gestures turn the right wheels')
print('2 30 % of all packets lost, both ways'); L=go(ev+E+openlock(G)+end(t+42),e,3,LOSS='0.3'); s=between(L,t,t+40,r'\[STAT\]'); q=[int(m) for l in s for m in re.findall(r'car OK, (\d+) %',l)]
chk(len(q)>=.95*len(s) and 20<sum(q)/max(1,len(q))<40,f'[STAT] shows {sum(q)/max(1,len(q)):.0f} % lost on average, connected in {len(q)}/{len(s)} lines'); w=wheels(L,G); chk(w>=11,f'{w}/12 gestures turn the right wheels')
print('3 car switched off for 10 s'); L=go(ev+E+openlock(G)+end(t+42),e,3,CAROFF=f'{t+10:.1f}-{t+20:.1f}')
chk(bool(between(L,t+13,t+20,'CAR LOST')) and not between(L,t+13,t+20,'car OK'),'"CAR LOST" while it is off'); chk(blinking(L,t+12.5,t+20)>=5,f'light blinks ({blinking(L,t+12.5,t+20)} times in 7.5 s)'); chk(blinking(L,t+22,t+40)==0 and bool(between(L,t+22,t+24,'car OK')),'connected again within 2 s, light steady')
G2=[g for g in G if g[0]>t+21.5]; w=wheels(L,G2); chk(w>=len(G2)-1,f'{w}/{len(G2)} gestures after that turn the right wheels')
print('4 car never switched on'); L=go(ev+end(t+12),e,3,CAROFF='0-999'); chk(bool(between(L,t,t+12,'no car heard')) and not between(L,0,t+12,'car OK|CAR LOST'),'"no car heard"'); chk(blinking(L,t,t+12)>=9,f'light blinks ({blinking(L,t,t+12)} times in 12 s)')
print('5 wheelchair box on the air too, its driver goes FORWARD again and again'); f=','.join(f'{t+i*4:.1f}-{t+i*4+2:.1f}' for i in range(10)); L=go(ev+E+openlock(G)+end(t+42),e,3,BOX='1',BOXF=f)
w=wheels(L,G); chk(w>=11,f'{w}/12 gestures turn the right wheels'); n=[l for q,l in L if l.startswith('WHEELS') and not any(a<q<a+3 for a,_ in G)]; chk(not n,f'moves that you did not make: {len(n)}'); chk(blinking(L,cal+1,t+40)==0,'light never blinks')
print('6 the same, S3 silent for 12 s in between (battery swap)'); L=go(ev+E+openlock(G)+end(t+42),e,3,BOX='1',BOXF=f,S3OFF=f'{t+8:.1f}-{t+20:.1f}'); n=between(L,t+8.6,t+20,'WHEELS'); chk(not n,f'the car stands still while the S3 is silent ({len(n)} moves)'); G2=[g for g in G if g[0]>t+20.5]; w=wheels(L,G2); chk(w>=len(G2)-1,f'{w}/{len(G2)} gestures after that turn the right wheels')
print('7 S3 falls silent in the middle of a move'); L0=go(ev+E+openlock(G)+end(t+12),e,3); m=[q for q,l in L0 if l.startswith('WHEELS')][0]; L=go(ev+E+openlock(G)+end(t+12),e,3,S3OFF=f'{m+.1:.3f}-{m+4:.3f}'); d=[float(re.search(r'for (\d+)',l)[1]) for q,l in L if l.startswith('WHEELS') and abs(q-m)<.05]; chk(bool(d) and d[0]<=620,f'the car stops by itself after {d and d[0]} ms')
print('\nALL OK' if not bad else f'\n{bad} BAD'); sys.exit(bad>0)
