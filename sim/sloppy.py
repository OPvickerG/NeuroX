"""calibration under stress: a part of the prompts is answered wrongly.  python3 sloppy.py <exe> <group> <N> <seed0>"""
import sys,fast
exe,g,N,s0=sys.argv[1],sys.argv[2],int(sys.argv[3]),int(sys.argv[4])
for sl in (0,.2,.4,.6):
    R=fast.group(exe,g,N,s0,{'LIFE_S':'0','SLOP':str(sl)}); z=fast.summ(R); P=sorted(100*r['ok']/max(1,r['n']) for r in R)
    print(f"{exe} {g} {int(100*sl):2d} % of the prompts wrong: right {z['pct']:5.1f} % (worst sessions {[round(v) for v in P[:4]]}) | unlock fails {z['unl']} | calibration not good {sum(not r['calgood'] for r in R)}/{N}, twice {z['cal2'] if 'cal2' in z else ''}, ready after {sorted(r['done'] for r in R)[N//2]:.0f} s",flush=True)
