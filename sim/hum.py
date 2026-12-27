"""mains hum from the start (also during the calibration): python3 hum.py <exe> <group> <N> <first seed>"""
import sys,fast
exe,g,N,s0=sys.argv[1],sys.argv[2],int(sys.argv[3]),int(sys.argv[4])
for m in [int(v) for v in sys.argv[5].split(',')]:
    R=fast.group(exe,g,N,s0,{'MAINS':str(m),'LIFE_S':'0'}); z=fast.summ(R); print(f"{exe} {g} hum +-{m:4d}: right {z['pct']:5.1f} % | unlock fails {z['unl']} | relock {z['relock']} | calibrations not good {sum(not r['calgood'] for r in R)}/{N} | first move {z['lat'] if 'lat' in z else ''}",flush=True)
