"""ALL of you in one model: your real recording (signal shapes, noise, wander, quick bites, quick doubles) + every
earlier 'virtual you' situation (different day, tired, sweaty, rushed) mixed at random in every session.
usage: python3 me_full.py ./sim <real|full> <N sessions> [out.json]
  real : you exactly as in your recording, driving the way you did
  full : a random mix of everything we know about you, a new mix every session"""
import sys, os, json, random
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import everyone as E
REAL = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'real_you.json')))

def you(seed, scen):
    r = random.Random(seed * 6151 + 91)
    p = dict(E.YOU); p.update(REAL)
    p['_react'] = r.uniform(0.3, 0.5); p['_ready'] = r.uniform(0.4, 0.8)
    p['_pause'] = (r.uniform(0.7, 1.0), r.uniform(1.5, 2.0)); p['_sqz'] = r.uniform(3.4, 3.9)
    p['_blinkrate'] = r.uniform(10, 18); p['_inv'] = []; p['_group'] = scen
    p['_calCD'] = p['CD']; p['_slow'] = 0.0
    mix = []
    if scen == 'full':
        if r.random() < 0.5:                                     # you follow the prompt: bite longer (0.5-0.9 s)
            p['_calCD'] = r.uniform(0.5, 0.9); mix.append('long bites'); p['CD'] = p['_calCD'] * r.uniform(0.7, 1.0)
            if r.random() < 0.4: p['CD'] = REAL['CD'] * r.uniform(0.9, 1.3); mix.append('calibrates long, drives short')
        for k in ('VN', 'HN', 'BA', 'BE', 'CE', 'CDC', 'SQE', 'SQDC', 'SQLOBE', 'FQE', 'CHE', 'TKE', 'VLF', 'HLF'):
            p[k] *= r.uniform(0.8, 1.2)                          # electrodes never sit exactly the same
        p['_slow'] = r.uniform(0, 0.6)                           # how often your doubles are slow ones
        if r.random() < 0.25:
            p['BT'] = r.uniform(1.15, 1.45); p['BA'] *= r.uniform(0.8, 0.95); p['SQE'] *= r.uniform(0.7, 0.9)
            p['_react'] = r.uniform(0.5, 0.9); p['_blinkrate'] = r.uniform(16, 26); mix.append('tired')
        if r.random() < 0.25:
            k = r.uniform(1.2, 1.7); p['VN'] *= k; p['HN'] *= k; p['MAINS'] = r.uniform(5, 15); p['VDR'] = r.uniform(10, 40); p['HDR'] = r.uniform(50, 200); mix.append('sweaty')
        if r.random() < 0.25:
            p['_pause'] = (r.uniform(0.4, 0.6), r.uniform(0.8, 1.1)); mix.append('rushed')
        p['_mix'] = mix
    return p

def gesture_items(k, t, p):
    r = random.Random(int(t * 1000) * 31 + 7)                    # every double has its own speed, as in your recording
    if k == 'B': return [f"B@{t:.3f}"], 1.05
    if k == 'BB':
        u = r.random()
        g = r.uniform(0.35, 0.60) if u < 0.30 + 0.5 * p['_slow'] else r.uniform(0.18, 0.23) if u < 0.70 + 0.2 * p['_slow'] else r.uniform(0.24, 0.34)
        g *= p.get('BT', 1); w = 0.72 if g < 0.24 else 0.85 if g < 0.32 else 1.0
        return [f"B{w}@{t:.3f}", f"B{w}@{t + g:.3f}"], g + 0.3
    cd = p['CD'] * r.uniform(0.9, 1.15)
    if k == 'C': return [f"C{cd:.3f}@{t:.3f}"], 1.6 + max(0, cd - 0.7)
    g = r.uniform(0.30, 0.55) if r.random() < 0.35 + 0.4 * p['_slow'] else r.uniform(0.11, 0.24)
    return [f"C{cd:.3f}@{t:.3f}", f"C{cd * r.uniform(.9, 1.1):.3f}@{t + cd + g:.3f}"], cd + g + 0.95 + cd * 0.3

def calibrate_auto(exe, p, seed, nv):
    q = dict(p); q['CD'] = p['_calCD']
    rc = p['_react']
    rules = [(r'\[AUTO\] BLINK', lambda t: [f"B@{t + rc:.2f}"]), (r'\[AUTO\] CLENCH', lambda t: [f"C{p['_calCD']:.3f}@{t + rc:.2f}"]),
             (r'\[AUTO\] CLOSE', lambda t: [f"Q{3.0 + 0.5 * rc:.2f}@{t + rc:.2f}"])]
    return E.follow(exe, p, seed, [], rules, 15, nv_out=nv)

def patch(scen):
    E.person = lambda seed: you(seed, scen)
    E.gesture_items = gesture_items
    E.calibrate_auto = calibrate_auto

if __name__ == "__main__":
    exe, scen, N = sys.argv[1], sys.argv[2], int(sys.argv[3]); outf = sys.argv[4] if len(sys.argv) > 4 else None
    patch(scen); s0 = int(os.environ.get('SEED0', '1000'))
    with ThreadPoolExecutor(max_workers=2) as ex: RES = list(ex.map(lambda s: E.test(exe, 'auto', s), range(s0, s0 + N)))
    ok = sum(x['drive']['ok'] for x in RES); n = sum(x['drive']['n'] for x in RES)
    wrong = Counter(); [wrong.update(x['drive']['wrong']) for x in RES]
    per = Counter(); tot = Counter()
    S = dict(scen=scen, sessions=N, ok=ok, n=n, pct=round(100 * ok / n, 1), wrongmove=sum(x['drive']['wrongmove'] for x in RES), wrong=dict(wrong.most_common()),
             unlock_fail=sum(x['drive']['unl_fail'] for x in RES), unlock_tries=sum(x['drive']['tries'] for x in RES), relock_mid=sum(x['drive']['relock_mid'] for x in RES),
             false_unlocks=sum(x['life']['unlocks'] for x in RES), locked_moves=sum(x['life']['moves'] for x in RES), life_min=4 * N,
             worst=sorted((round(100 * x['drive']['ok'] / x['drive']['n']), x['seed']) for x in RES)[:6], calfail=sum(not any('calibrated for you' in c for c in x.get('cal', [])) for x in RES))
    print(json.dumps(S))
    if outf: json.dump(dict(summary=S, runs=RES), open(outf, 'w'), default=lambda o: dict(o))
