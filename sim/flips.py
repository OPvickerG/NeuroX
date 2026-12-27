"""does the code see which way round the forehead electrodes are?  python3 flips.py <exe> <groups> <N> <first seed>"""
import sys,fast,re
from faultlib import calib,pmap
exe,gs,N,s0=sys.argv[1],sys.argv[2].split(','),int(sys.argv[3]),int(sys.argv[4])
for g in gs:
    for f in (0,1):
        def one(s):
            e,p=fast.params(g,s); e=dict(e,**({'FLIPV':'1'} if f else {})); ev,cal,L=calib(exe,e,p,s,end=140); return sum('the other way round' in l for _,l in L),cal or 999
        R=pmap(one,range(s0,s0+N)); right=sum((n%2)==f for n,_ in R); print(f'{g:9s} electrodes {"swapped" if f else "normal "}: seen right {right}/{N}, turned {[n for n,_ in R if n not in (0,1)] or "at most once"}, calibration takes {sorted(c for _,c in R)[N//2]:.0f} s (longest {max(c for _,c in R):.0f})',flush=True)
