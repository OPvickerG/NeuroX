"""electrodes the wrong way round, and dirty mains hum. python3 swap.py <exe> <group> <N> <seed0>"""
import sys,fast
exe,g,N,s0=sys.argv[1],sys.argv[2],int(sys.argv[3]),int(sys.argv[4])
def show(nm,f):
    R=[]
    from concurrent.futures import ThreadPoolExecutor
    with ThreadPoolExecutor(2) as ex: R=list(ex.map(lambda s:fast.one(exe,g,s,f(fast.params(g,s)[0])),range(s0,s0+N)))
    z=fast.summ(R); print(f"{exe} {g} {nm:44s} right {z['pct']:5.1f} % | unlock fails {z['unl']} | calibrations not good {sum(not r['calgood'] for r in R)}/{N} | {str(z.get('wrong'))[:90]}",flush=True)
L={'LIFE_S':'0'}
show('normal',lambda e:dict(L))
show('forehead electrodes swapped',lambda e:dict(L,FLIPV='1'))
show('temple electrodes swapped',lambda e:dict(L,FLIPH='1'))
for m,f,h2,h3 in ((300,49.8,.03,.08),(600,50.2,.03,.08),(600,49.7,.05,.15)): show(f'hum +-{m}, {f} Hz, overtones {int(100*h2)} + {int(100*h3)} %',lambda e:dict(L,MAINS=str(m),HUMF=str(f),HUM2=str(h2),HUM3=str(h3)))
