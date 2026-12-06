"""Small 2-layer grid router for the NeuroX box board (KiCad 7 'pcbnew' API).

A* on a 0.3175 mm grid (1/8 of 2.54), both copper layers, 45 degree moves, vias between layers.
Every cell a track passes through keeps (half width + clearance + margin) away from copper of other nets,
pads, holes and the board edge, so the result passes KiCad's DRC. Power nets are routed first and wider.
Multi-pin nets grow as a tree: each new pad is joined to the nearest copper already on that net.
"""
import heapq, math
import numpy as np
import pcbnew

G = 0.3175                 # grid (mm)
MARGIN = 0.06              # extra clearance for the grid
EDGE = 0.45                # copper keep-out from the board edge (mm)
VIA_D, VIA_DRILL = 0.8, 0.4
VIA_COST, DIAG = 12.0, math.sqrt(2)


class Router:
    def __init__(self, board, org, w, h, widths, clear):
        self.b, self.org, self.W, self.H = board, org, w, h
        self.widths, self.clear = widths, clear                      # net -> track width, net -> clearance
        self.nx, self.ny = int(round(w / G)) + 1, int(round(h / G)) + 1
        xs = np.arange(self.nx) * G; ys = np.arange(self.ny) * G
        self.X, self.Y = np.meshgrid(xs, ys, indexing="ij")
        self.items = []            # (net, layer or None=both, kind, geometry, halfwidth)
        self.pads = {}             # net -> list of (x, y, shape, hx, hy)
        for fp in board.GetFootprints():
            for p in fp.Pads():
                x = pcbnew.ToMM(p.GetPosition().x) - org[0]; y = pcbnew.ToMM(p.GetPosition().y) - org[1]
                sx, sy = pcbnew.ToMM(p.GetSize().x), pcbnew.ToMM(p.GetSize().y)
                if p.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH:
                    sx = sy = max(sx, pcbnew.ToMM(p.GetDrillSize().x))
                rect = p.GetShape() == pcbnew.PAD_SHAPE_RECT or abs(sx - sy) > 1e-3
                net = p.GetNetname() or None
                self.items.append((net, None, "rect" if rect else "circ", (x, y), (sx / 2, sy / 2)))
                if net: self.pads.setdefault(net, []).append((x, y, sx / 2, sy / 2))
        self.tracks = []           # (net, layer, x0, y0, x1, y1, width)
        self.vias = []             # (net, x, y)

    # ---------------------------------------------------------------- blocking masks
    def _dist(self, kind, geo, half, win):
        X, Y = self.X[win], self.Y[win]
        if kind == "circ":
            return np.hypot(X - geo[0], Y - geo[1]) - half[0]
        if kind == "rect":
            dx = np.maximum(np.abs(X - geo[0]) - half[0], 0); dy = np.maximum(np.abs(Y - geo[1]) - half[1], 0)
            return np.hypot(dx, dy)
        x0, y0, x1, y1 = geo                                          # segment
        vx, vy = x1 - x0, y1 - y0; L2 = vx * vx + vy * vy or 1e-9
        t = np.clip(((X - x0) * vx + (Y - y0) * vy) / L2, 0, 1)
        return np.hypot(X - (x0 + t * vx), Y - (y0 + t * vy)) - half[0]

    def _window(self, bbox, r):
        x0, y0, x1, y1 = bbox
        i0, i1 = max(0, int((x0 - r) / G) - 1), min(self.nx, int((x1 + r) / G) + 2)
        j0, j1 = max(0, int((y0 - r) / G) - 1), min(self.ny, int((y1 + r) / G) + 2)
        return (slice(i0, i1), slice(j0, j1))

    def mask(self, net, half):
        """blocked[layer] for a conductor of half width `half` on net `net`"""
        c = self.clear.get(net, 0.2)
        blk = [np.zeros((self.nx, self.ny), bool), np.zeros((self.nx, self.ny), bool)]
        e = EDGE + half
        for bl in blk:
            bl[self.X < e] = True; bl[self.X > self.W - e] = True; bl[self.Y < e] = True; bl[self.Y > self.H - e] = True
        objs = [(n, l, k, g, h) for (n, l, k, g, h) in self.items]
        objs += [(n, l, "seg", (x0, y0, x1, y1), (w / 2,)) for (n, l, x0, y0, x1, y1, w) in self.tracks]
        objs += [(n, None, "circ", (x, y), (VIA_D / 2,)) for (n, x, y) in self.vias]
        for (n, layer, kind, geo, h) in objs:
            if n == net and n is not None: continue
            cc = max(c, self.clear.get(n, 0.2)) + MARGIN
            r = half + cc + max(h)
            if kind == "seg": bbox = (min(geo[0], geo[2]), min(geo[1], geo[3]), max(geo[0], geo[2]), max(geo[1], geo[3]))
            else: bbox = (geo[0] - h[0], geo[1] - h[-1], geo[0] + h[0], geo[1] + h[-1])
            win = self._window(bbox, half + cc + 0.1)
            d = self._dist(kind, geo, h, win)
            hit = d < half + cc
            for L in ((0, 1) if layer is None else (layer,)):
                blk[L][win] |= hit
        return blk

    # ---------------------------------------------------------------- one net
    def cell(self, x, y): return int(round(x / G)), int(round(y / G))

    def pad_cells(self, pad, free):
        x, y, hx, hy = pad
        out = []
        ci, cj = self.cell(x, y)
        for i in range(ci - 3, ci + 4):
            for j in range(cj - 3, cj + 4):
                if 0 <= i < self.nx and 0 <= j < self.ny and abs(i * G - x) <= hx * 0.55 and abs(j * G - y) <= hy * 0.55:
                    for L in (0, 1):
                        if not free[L][i, j]: out.append((L, i, j))
        return out

    def astar(self, starts, goals, free, vfree):
        goalset = set(goals)
        gx = np.array([g[1] for g in goals]); gy = np.array([g[2] for g in goals])
        def h(i, j): return float(np.min(np.hypot(gx - i, gy - j))) * 0.98
        openq, best, prev = [], {}, {}
        for s in starts:
            best[s] = 0.0; heapq.heappush(openq, (h(s[1], s[2]), 0.0, s))
        moves = [(1, 0, 1.0), (-1, 0, 1.0), (0, 1, 1.0), (0, -1, 1.0), (1, 1, DIAG), (1, -1, DIAG), (-1, 1, DIAG), (-1, -1, DIAG)]
        while openq:
            f_, gcost, s = heapq.heappop(openq)
            if gcost > best.get(s, 1e18) + 1e-9: continue
            if s in goalset:
                path = [s]
                while path[-1] in prev: path.append(prev[path[-1]])
                return path[::-1]
            L, i, j = s
            nb = []
            for di, dj, c in moves:
                a, bq = i + di, j + dj
                if 0 <= a < self.nx and 0 <= bq < self.ny and free[L][a, bq]:
                    if di and dj and not (free[L][a, j] or free[L][i, bq]): continue
                    nb.append(((L, a, bq), c + (0.15 if (L == 0) == (di != 0 and dj == 0) else 0)))   # mild layer preference
            if vfree[i, j]: nb.append(((1 - L, i, j), VIA_COST))
            for t, c in nb:
                ng = gcost + c
                if ng < best.get(t, 1e18):
                    best[t] = ng; prev[t] = s; heapq.heappush(openq, (ng + h(t[1], t[2]), ng, t))
        return None

    def route_net(self, net):
        w = self.widths.get(net, 0.3); half = w / 2
        blk = self.mask(net, half); vb = self.mask(net, VIA_D / 2)
        free = [~blk[0], ~blk[1]]; vfree = ~(vb[0] | vb[1])
        pads = self.pads[net]
        # order: start with the pad nearest the others' centre, then always the nearest unconnected pad
        cx = np.mean([p[0] for p in pads]); cy = np.mean([p[1] for p in pads])
        done = [min(pads, key=lambda p: math.hypot(p[0] - cx, p[1] - cy))]
        todo = [p for p in pads if p is not done[0]]
        tree = set(self.pad_cells(done[0], blk))
        paths = []
        while todo:
            p = min(todo, key=lambda q: min(math.hypot(q[0] - d[0], q[1] - d[1]) for d in done))
            starts = self.pad_cells(p, blk)
            if not starts: return False, f"{net}: pad at {p[:2]} has no free cell"
            path = self.astar(starts, list(tree), free, vfree)
            if path is None: return False, f"{net}: no path to pad at ({p[0]:.2f}, {p[1]:.2f})"
            paths.append(path); tree |= set(path); tree |= set(starts); done.append(p); todo.remove(p)
        self._commit(net, w, paths)
        return True, f"{net}: {len(paths)} connections"

    def _commit(self, net, w, paths):
        for path in paths:
            seg_start = path[0]
            for k in range(1, len(path)):
                a, bq = path[k - 1], path[k]
                if a[0] != bq[0]:                                      # via
                    if seg_start != a: self._seg(net, w, seg_start, a)
                    self.vias.append((net, a[1] * G, a[2] * G)); seg_start = bq; continue
                nxt = path[k + 1] if k + 1 < len(path) else None
                straight = nxt is not None and nxt[0] == bq[0] and (nxt[1] - bq[1], nxt[2] - bq[2]) == (bq[1] - a[1], bq[2] - a[2])
                if not straight:
                    self._seg(net, w, seg_start, bq); seg_start = bq

    def _seg(self, net, w, a, b):
        if (a[1], a[2]) == (b[1], b[2]): return
        self.tracks.append((net, a[0], a[1] * G, a[2] * G, b[1] * G, b[2] * G, w))

    def rip(self, net):
        self.tracks = [t for t in self.tracks if t[0] != net]; self.vias = [v for v in self.vias if v[0] != net]

    # ---------------------------------------------------------------- write into the board
    def write(self):
        b, o = self.b, self.org
        V = lambda x, y: pcbnew.VECTOR2I(pcbnew.FromMM(o[0] + x), pcbnew.FromMM(o[1] + y))
        for (net, L, x0, y0, x1, y1, w) in self.tracks:
            t = pcbnew.PCB_TRACK(b); t.SetStart(V(x0, y0)); t.SetEnd(V(x1, y1)); t.SetWidth(pcbnew.FromMM(w))
            t.SetLayer(pcbnew.F_Cu if L == 0 else pcbnew.B_Cu); t.SetNet(b.FindNet(net)); b.Add(t)
        for (net, x, y) in self.vias:
            v = pcbnew.PCB_VIA(b); v.SetPosition(V(x, y)); v.SetWidth(pcbnew.FromMM(VIA_D)); v.SetDrill(pcbnew.FromMM(VIA_DRILL))
            v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); v.SetNet(b.FindNet(net)); b.Add(v)


def route_board(board, org, w, h, widths, clear, order, tries=6):
    import random
    rnd = random.Random(1)
    order = list(order)
    for attempt in range(tries):
        r = Router(board, org, w, h, widths, clear)
        failed, log = [], []
        for net in order:
            ok, msg = r.route_net(net); log.append(msg)
            if not ok: failed.append(net)
        print(f"  routing pass {attempt + 1}: {len(order) - len(failed)}/{len(order)} nets" + (f", failed: {failed}" if failed else ""))
        if not failed:
            r.write(); return r, log
        order = failed + [n for n in order if n not in failed]          # hard nets first next time
        if attempt >= 2:                                                # then shuffle the easy ones a bit
            tail = order[len(failed):]; rnd.shuffle(tail); order = failed + tail
    raise SystemExit("could not route: " + ", ".join(failed))
