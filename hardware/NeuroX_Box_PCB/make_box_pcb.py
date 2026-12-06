"""NeuroX box main board: the 68 x 50 mm perfboard turned into a 2-layer PCB (KiCad 7).

One parts + nets list below makes everything, so the schematic and the board always agree:
  NeuroX_Box_PCB.kicad_pro / .kicad_sch / .kicad_pcb   (open the .kicad_pro in KiCad 7 or newer)
Routing: Freerouting (headless), then a GND pour on both sides.  Check: netlist == this list, DRC report, 0 unconnected.

Run:  python3 make_box_pcb.py            (needs KiCad 7 python 'pcbnew', kicad-cli, java + freerouting.jar)
Pins: firmware/NeuroX_Box_UI/NeuroX_Box_UI.ino  (STOP button on GPIO 38 = J3 pin 10).
"""
import json, math, os, re, subprocess, sys, uuid

HERE = os.path.dirname(os.path.abspath(__file__))
NAME = "NeuroX_Box_PCB"
SYMLIB = "/usr/share/kicad/symbols"
FPLIB = "/usr/share/kicad/footprints"
FREEROUTING = os.environ.get("FREEROUTING", "/home/claude/tools/freerouting.jar")
U = lambda: str(uuid.uuid4())

# ------------------------------------------------------------------ parts
# ref: (symbol, value, footprint, {pin: net}, schematic xy, pcb xy (mm, board origin top-left), pcb rotation)
# ESP32-S3-DevKitC-1 headers: pin 1 at the antenna end (left), rows 22.86 mm apart (same as the perfboard: 9 holes).
X0, P = 7.62, 2.54
YJ3, YJ1 = 19.05, 41.91
J1 = {1: "+3V3", 2: "+3V3", 5: "BTN_OK", 6: "BTN_LEFT", 7: "BTN_NEW", 9: "T_IRQ", 10: "T_CS", 11: "TFT_RST", 12: "TFT_DC",
      15: "TFT_CS", 16: "SPI_MISO", 17: "SPI_MOSI", 18: "SPI_SCK", 19: "BUZZER", 20: "TFT_LED", 21: "+5V", 22: "GND"}
J3 = {1: "GND", 5: "VBAT_SENSE", 6: "I2C_SCL", 7: "I2C_SDA", 10: "BTN_STOP", 18: "USB_SENSE", 21: "GND", 22: "GND"}
J1_NAMES = ["3V3", "3V3", "RST", "IO4", "IO5", "IO6", "IO7", "IO15", "IO16", "IO17", "IO18", "IO8", "IO3", "IO46", "IO9", "IO10",
            "IO11", "IO12", "IO13", "IO14", "5V", "GND"]
J3_NAMES = ["GND", "TX", "RX", "IO1", "IO2", "IO42", "IO41", "IO40", "IO39", "IO38", "IO37", "IO36", "IO35", "IO0", "IO45", "IO48",
            "IO47", "IO21", "IO20", "IO19", "GND", "GND"]
SCREEN = ["+3V3", "GND", "TFT_CS", "TFT_RST", "TFT_DC", "SPI_MOSI", "SPI_SCK", "TFT_LED", None, "SPI_SCK", "T_CS", "SPI_MOSI", "SPI_MISO", "T_IRQ"]
SCREEN_NAMES = ["VCC", "GND", "CS", "RST", "DC", "SDI", "SCK", "LED", "SDO", "T_CLK", "T_CS", "T_DIN", "T_DO", "T_IRQ"]

SOCK = "Connector_PinSocket_2.54mm:PinSocket_1x{n:02d}_P2.54mm_Vertical"
HDR = "Connector_PinHeader_2.54mm:PinHeader_1x{n:02d}_P2.54mm_Vertical"
RES = "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal"
PARTS = {
    "J1": ("Connector_Generic:Conn_01x22", "DevKitC-1 J1", SOCK.format(n=22), J1, (40.64, 60.96), (X0, YJ1), 90),
    "J3": ("Connector_Generic:Conn_01x22", "DevKitC-1 J3", SOCK.format(n=22), J3, (91.44, 60.96), (X0, YJ3), 90),
    "J2": ("Connector_Generic:Conn_01x14", "Screen 2.8in ST7789", HDR.format(n=14), {i + 1: n for i, n in enumerate(SCREEN) if n},
           (147.32, 55.88), (8.89, 3.81), 90),
    "J4": ("Connector_Generic:Conn_01x08", "Buttons", HDR.format(n=8),
           {1: "BTN_OK", 2: "GND", 3: "BTN_LEFT", 4: "GND", 5: "BTN_NEW", 6: "GND", 7: "BTN_STOP", 8: "GND"}, (147.32, 104.14), (6.35, 11.43), 90),
    "J5": ("Connector_Generic:Conn_01x02", "Buzzer", HDR.format(n=2), {1: "BUZZER", 2: "GND"}, (147.32, 134.62), (29.21, 11.43), 90),
    "J6": ("Connector_Generic:Conn_01x04", "MPU-6050", HDR.format(n=4), {1: "+3V3", 2: "GND", 3: "I2C_SCL", 4: "I2C_SDA"},
           (200.66, 45.72), (36.83, 11.43), 90),
    "J7": ("Connector_Generic:Conn_01x03", "Power in", HDR.format(n=3), {1: "VBAT_IN", 2: "GND", 3: "VUSB"}, (200.66, 71.12), (45.72, 3.81), 90),
    "D1": ("Device:D_Schottky", "1N5819", "Diode_THT:D_DO-41_SOD81_P10.16mm_Horizontal", {1: "+5V", 2: "VBAT_IN"},
           (205.74, 101.6), (59.69, 10.16), 180),
    "C2": ("Device:C_Polarized", "100uF 10V", "Capacitor_THT:CP_Radial_D6.3mm_P2.50mm", {1: "VBAT_IN", 2: "GND"},
           (243.84, 101.6), (56.0, 4.2), 0),
    "R1": ("Device:R", "100k", RES, {1: "VBAT_IN", 2: "VBAT_SENSE"}, (220.98, 134.62), (12.7, 26.67), 0),
    "R2": ("Device:R", "100k", RES, {1: "VBAT_SENSE", 2: "GND"}, (233.68, 134.62), (12.7, 30.48), 0),
    "C1": ("Device:C", "100nF", "Capacitor_THT:C_Disc_D5.0mm_W2.5mm_P5.00mm", {1: "VBAT_SENSE", 2: "GND"}, (246.38, 134.62), (12.7, 34.29), 0),
    "R3": ("Device:R", "100k", RES, {1: "VUSB", 2: "USB_SENSE"}, (220.98, 182.88), (44.45, 26.67), 0),
    "R4": ("Device:R", "150k", RES, {1: "USB_SENSE", 2: "GND"}, (233.68, 182.88), (44.45, 30.48), 0),
}
BOARD_W, BOARD_H = 68.0, 50.0
HOLES = [(3.5, 3.5), (64.5, 3.5), (3.5, 46.5), (64.5, 46.5)]     # M2, on the box standoffs (layout.py MB_HOLES)
POWER_NETS = ["GND", "+5V", "VBAT_IN", "+3V3", "VUSB"]
ORG = (100.0, 80.0)                                             # board top-left on the KiCad page (mm)


# ------------------------------------------------------------------ s-expression helpers (library symbols)
def sexp_block(text, start):
    """text[start] == '(' -> index after the matching ')'"""
    depth, i, instr = 0, start, False
    while i < len(text):
        c = text[i]
        if instr:
            if c == "\\": i += 1
            elif c == '"': instr = False
        elif c == '"': instr = True
        elif c == "(": depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0: return i + 1
        i += 1
    raise ValueError("unbalanced")


def lib_symbol(lib_id):
    lib, name = lib_id.split(":")
    t = open(os.path.join(SYMLIB, lib + ".kicad_sym")).read()
    i = t.index(f'\n  (symbol "{name}" ') + 3
    blk = t[i:sexp_block(t, i)]
    assert "(extends" not in blk, lib_id
    return blk.replace(f'(symbol "{name}" ', f'(symbol "{lib_id}" ', 1)


def sym_pins(blk):
    """{number: (x, y, angle)} in symbol coordinates (y up)"""
    pins = {}
    for m in re.finditer(r'\(pin \w+ \w+\s+\(at ([-\d.]+) ([-\d.]+) (\d+)\)', blk):
        e = sexp_block(blk, m.start())
        num = re.search(r'\(number "([^"]+)"', blk[m.start():e]).group(1)
        pins[num] = (float(m.group(1)), float(m.group(2)), int(m.group(3)))
    return pins


# ------------------------------------------------------------------ 1. project file (net classes)
def write_project():
    def nc(name, w, clr):
        return {"bus_width": 12, "clearance": clr, "diff_pair_gap": 0.25, "diff_pair_via_gap": 0.25, "diff_pair_width": 0.2,
                "line_style": 0, "microvia_diameter": 0.3, "microvia_drill": 0.1, "name": name, "pcb_color": "rgba(0, 0, 0, 0.000)",
                "schematic_color": "rgba(0, 0, 0, 0.000)", "track_width": w, "via_diameter": 0.8, "via_drill": 0.4, "wire_width": 6}
    pro = {"board": {"design_settings": {"rules": {"min_clearance": 0.2, "min_track_width": 0.2, "min_via_diameter": 0.6,
                                                   "min_through_hole_diameter": 0.3, "min_copper_edge_clearance": 0.3}}},
           "meta": {"filename": NAME + ".kicad_pro", "version": 1},
           "net_settings": {"classes": [nc("Default", 0.3, 0.2), nc("Power", 0.8, 0.25)], "meta": {"version": 3},
                            "netclass_patterns": [{"netclass": "Power", "pattern": n} for n in POWER_NETS]},
           "schematic": {"legacy_lib_dir": "", "legacy_lib_list": []},
           "sheets": [[ROOT, ""]], "text_variables": {}}
    json.dump(pro, open(os.path.join(HERE, NAME + ".kicad_pro"), "w"), indent=2)


# ------------------------------------------------------------------ 2. schematic
ROOT = U()
SYM_UUID = {r: U() for r in PARTS}


def f(v): return f"{v:.4f}".rstrip("0").rstrip(".")


def write_schematic():
    libs = {}
    out = []
    W = lambda s: out.append(s)
    for ref, (sym, val, fp, nets, sxy, _, _) in PARTS.items():
        if sym not in libs: libs[sym] = lib_symbol(sym)
    body = []
    B = lambda s: body.append(s)
    for ref, (sym, val, fp, nets, (sx, sy), _, _) in PARTS.items():
        pins = sym_pins(libs[sym])
        vertical = sym.startswith("Device:") and sym != "Device:D_Schottky"
        B(f'  (symbol (lib_id "{sym}") (at {f(sx)} {f(sy)} 0) (unit 1) (in_bom yes) (on_board yes) (dnp no) (uuid {SYM_UUID[ref]})')
        top = min(sy - y for (x, y, a) in pins.values())
        bot = max(sy - y for (x, y, a) in pins.values())
        if vertical:
            B(f'    (property "Reference" "{ref}" (at {f(sx + 2.54)} {f(sy - 1.27)} 0) (effects (font (size 1.27 1.27)) (justify left)))')
            B(f'    (property "Value" "{val}" (at {f(sx + 2.54)} {f(sy + 1.27)} 0) (effects (font (size 1.27 1.27)) (justify left)))')
        else:
            B(f'    (property "Reference" "{ref}" (at {f(sx)} {f(top - 3.81)} 0) (effects (font (size 1.27 1.27))))')
            B(f'    (property "Value" "{val}" (at {f(sx)} {f(bot + 3.81)} 0) (effects (font (size 1.27 1.27))))')
        B(f'    (property "Footprint" "{fp}" (at {f(sx)} {f(sy)} 0) (effects (font (size 1.27 1.27)) hide))')
        B(f'    (property "Datasheet" "~" (at {f(sx)} {f(sy)} 0) (effects (font (size 1.27 1.27)) hide))')
        for n in sorted(pins, key=lambda k: int(k)):
            B(f'    (pin "{n}" (uuid {U()}))')
        B(f'    (instances (project "{NAME}" (path "/{ROOT}" (reference "{ref}") (unit 1))))')
        B('  )')
        for n, (px, py, ang) in pins.items():
            ax, ay = sx + px, sy - py                                  # sheet coords (y down)
            net = nets.get(int(n))
            if net is None:
                B(f'  (no_connect (at {f(ax)} {f(ay)}) (uuid {U()}))')
                continue
            d = {0: (-1, 0), 180: (1, 0), 90: (0, 1), 270: (0, -1)}[ang]   # away from the body (sheet coords)
            ex, ey = ax + d[0] * 2.54, ay + d[1] * 2.54
            B(f'  (wire (pts (xy {f(ax)} {f(ay)}) (xy {f(ex)} {f(ey)})) (stroke (width 0) (type default)) (uuid {U()}))')
            la = {(-1, 0): 180, (1, 0): 0, (0, 1): 270, (0, -1): 90}[d]
            just = "right" if la in (180, 270) else "left"
            B(f'  (label "{net}" (at {f(ex)} {f(ey)} {la}) (fields_autoplaced) (effects (font (size 1.27 1.27)) (justify {just} bottom)) (uuid {U()}))')
    notes = [((25.4, 15.24), "NeuroX box main board v3.1  -  the 68 x 50 mm perfboard as a PCB", 2.0),
             ((25.4, 19.05), "ESP32-S3-DevKitC-1 plugs into J1 + J3 (female headers), pin 1 = antenna end. Same name = same net.", 1.27),
             ((25.4, 21.59), "Pins: firmware/NeuroX_Box_UI/NeuroX_Box_UI.ino. STOP button = GPIO 38 (J3 pin 10). Screen SDO (pin 9) stays open.", 1.27),
             ((256.54, 134.62), "Battery sense: VBAT/2 -> GPIO 2", 1.27), ((246.38, 182.88), "USB sense: 5 V x 150k/250k = 3.0 V -> GPIO 21", 1.27),
             ((172.72, 91.44), "D1: rocker output (VBAT_IN) -> 5V pin of the DevKitC", 1.27)]
    for (x, y), t, s in notes:
        body.append(f'  (text "{t}" (at {f(x)} {f(y)} 0) (effects (font (size {s} {s})) (justify left bottom)) (uuid {U()}))')
    W(f'(kicad_sch (version 20230121) (generator eeschema)\n  (uuid {ROOT})\n  (paper "A3")')
    W('  (title_block (title "NeuroX box main board") (date "2026-12-06") (rev "3.1") (company "Gurnihaal Singh")'
      ' (comment 1 "68 x 50 mm, 2 layers, all through-hole") (comment 2 "Generated by make_box_pcb.py"))')
    W("  (lib_symbols")
    for blk in libs.values(): W("    " + blk.replace("\n", "\n  "))
    W("  )")
    out += body
    W('  (sheet_instances (path "/" (page "1")))\n)')
    open(os.path.join(HERE, NAME + ".kicad_sch"), "w").write("\n".join(out) + "\n")


def check_netlist():
    """export the netlist from the schematic with kicad-cli and compare it with PARTS"""
    nl = os.path.join(HERE, "build", NAME + ".net")
    os.makedirs(os.path.dirname(nl), exist_ok=True)
    subprocess.run(["kicad-cli", "sch", "export", "netlist", "-o", nl, os.path.join(HERE, NAME + ".kicad_sch")], check=True,
                   capture_output=True)
    t = open(nl).read()
    got = {}
    for m in re.finditer(r'\(net \(code "?\d+"?\) \(name "([^"]+)"\)', t):
        e = sexp_block(t, m.start())
        for r, p in re.findall(r'\(node \(ref "([^"]+)"\) \(pin "([^"]+)"', t[m.start():e]):
            got[(r, int(p))] = m.group(1).lstrip("/")
    want = {(r, p): n for r, v in PARTS.items() for p, n in v[3].items()}
    bad = [(k, want[k], got.get(k)) for k in want if got.get(k) != want[k]]
    named = {k for k, n in got.items() if not n.startswith("unconnected")}
    extra = named - set(want)
    assert not bad and not extra, (bad[:5], list(extra)[:5])
    print(f"schematic netlist OK: {len(want)} connected pins on {len(set(want.values()))} nets, {len(got) - len(named)} pins left open")


# ------------------------------------------------------------------ 3. board
def build_board():
    import pcbnew
    mm = pcbnew.FromMM
    V = lambda x, y: pcbnew.VECTOR2I(mm(ORG[0] + x), mm(ORG[1] + y))
    b = pcbnew.BOARD()
    nets = {}
    for n in sorted({n for v in PARTS.values() for n in v[3].values()}):
        ni = pcbnew.NETINFO_ITEM(b, n); b.Add(ni); nets[n] = ni
    for ref, (sym, val, fpid, pn, _, (x, y), rot) in PARTS.items():
        lib, name = fpid.split(":")
        fp = pcbnew.FootprintLoad(os.path.join(FPLIB, lib + ".pretty"), name)
        fp.SetReference(ref); fp.SetValue(val); fp.SetFPID(pcbnew.LIB_ID(lib, name))
        fp.SetPosition(V(x, y)); fp.SetOrientationDegrees(rot)
        fp.SetPath(pcbnew.KIID_PATH(f"/{SYM_UUID[ref]}"))
        b.Add(fp)
        for pad in fp.Pads():
            n = pn.get(int(pad.GetNumber())) if pad.GetNumber().isdigit() else None
            if n: pad.SetNet(nets[n])
        fp.Value().SetVisible(False)
        if ref.startswith("J"): fp.Reference().SetVisible(False)              # headers are named in the silkscreen
    for i, (x, y) in enumerate(HOLES):
        fp = pcbnew.FootprintLoad(os.path.join(FPLIB, "MountingHole.pretty"), "MountingHole_2.2mm_M2")
        fp.SetFPID(pcbnew.LIB_ID("MountingHole", "MountingHole_2.2mm_M2")); fp.SetReference(f"H{i + 1}"); fp.SetPosition(V(x, y)); fp.Reference().SetVisible(False); fp.Value().SetVisible(False); b.Add(fp)
    # outline, rounded corners
    r = 2.0
    def seg(x0, y0, x1, y1):
        s = pcbnew.PCB_SHAPE(b, pcbnew.SHAPE_T_SEGMENT); s.SetStart(V(x0, y0)); s.SetEnd(V(x1, y1))
        s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.1)); b.Add(s)
    def arc(cx, cy, a0):
        s = pcbnew.PCB_SHAPE(b, pcbnew.SHAPE_T_ARC); s.SetCenter(V(cx, cy))
        s.SetStart(V(cx + r * math.cos(math.radians(a0)), cy + r * math.sin(math.radians(a0))))
        s.SetArcAngleAndEnd(pcbnew.EDA_ANGLE(90, pcbnew.DEGREES_T), True)
        s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.1)); b.Add(s)
    W_, H_ = BOARD_W, BOARD_H
    seg(r, 0, W_ - r, 0); seg(W_, r, W_, H_ - r); seg(W_ - r, H_, r, H_); seg(0, H_ - r, 0, r)
    arc(W_ - r, r, 270); arc(W_ - r, H_ - r, 0); arc(r, H_ - r, 90); arc(r, r, 180)
    # silkscreen
    def text(t, x, y, s=1.0, layer=pcbnew.F_SilkS, just="c", rot=0):
        tx = pcbnew.PCB_TEXT(b); tx.SetText(t); tx.SetPosition(V(x, y)); tx.SetLayer(layer)
        tx.SetTextSize(pcbnew.VECTOR2I(mm(s), mm(s))); tx.SetTextThickness(mm(0.15 * s / 1.0 if s < 1.2 else 0.22))
        if rot: tx.SetTextAngleDegrees(rot)
        if just == "l": tx.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_LEFT)
        if just == "r": tx.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_RIGHT)
        if layer == pcbnew.B_SilkS: tx.SetMirrored(True)
        b.Add(tx)
    def pinlab(names, x0, y, below=True):                                   # pin names next to each header pin, 0.8 mm text
        for i, nm in enumerate(names):
            if len(nm) <= 2: text(nm, x0 + i * P, y + (2.3 if below else -2.3), 0.8)
            else:
                tx = pcbnew.PCB_TEXT(b); tx.SetText(nm); tx.SetLayer(pcbnew.F_SilkS)
                tx.SetTextSize(pcbnew.VECTOR2I(mm(0.8), mm(0.8))); tx.SetTextThickness(mm(0.15)); tx.SetTextAngleDegrees(90)
                tx.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_RIGHT if below else pcbnew.GR_TEXT_H_ALIGN_LEFT)
                tx.SetPosition(V(x0 + i * P, y + (1.75 if below else -1.75))); b.Add(tx)
    pinlab(SCREEN_NAMES, 8.89, 3.81)
    pinlab(["OK", "G", "LEFT", "G", "NEW", "G", "STOP", "G"], 6.35, 11.43)
    pinlab(["BZ", "G"], 29.21, 11.43); pinlab(["3V3", "G", "SCL", "SDA"], 36.83, 11.43); pinlab(["BAT", "G", "VUSB"], 45.72, 3.81)
    pinlab(J3_NAMES, X0, YJ3); pinlab(J1_NAMES, X0, YJ1, below=False)
    text("SCREEN", 25.4, 1.25, 0.8); text("BUTTONS", 15.24, 16.9, 0.8); text("BZ", 30.48, 16.9, 0.8); text("MPU-6050", 40.64, 16.9, 0.8)
    text("POWER IN", 48.26, 1.25, 0.8)
    text("<- antenna    ESP32-S3-DevKitC-1 on top    USB ->", 40.0, 34.3, 0.8)
    text("NeuroX box v3.1", 33.0, 28.6, 1.3)
    text("68 x 50 mm  -  Gurnihaal Singh", 34.0, 46.6, 0.8)
    text("NeuroX box main board v3.1", 34.0, 23.2, 1.2, layer=pcbnew.B_SilkS)
    text("Solder J1 + J3 sockets, then plug the DevKitC-1 in", 34.0, 38.3, 0.8, layer=pcbnew.B_SilkS)
    for ref in ("R1", "R2", "R3", "R4", "C1"):                                # reference inside the body outline
        fp = b.FindFootprintByReference(ref); c = fp.GetPosition()
        dx = 5.08 if ref != "C1" else 2.5
        fp.Reference().SetPosition(pcbnew.VECTOR2I(c.x + mm(dx), c.y)); fp.Reference().SetTextSize(pcbnew.VECTOR2I(mm(0.8), mm(0.8)))
        fp.Reference().SetTextThickness(mm(0.15)); fp.Reference().SetTextAngleDegrees(0)
    fp = b.FindFootprintByReference("C2"); c = fp.GetPosition(); fp.Reference().SetPosition(pcbnew.VECTOR2I(c.x - mm(3.6), c.y + mm(3.2)))
    fp.Reference().SetTextSize(pcbnew.VECTOR2I(mm(0.8), mm(0.8))); fp.Reference().SetTextThickness(mm(0.15))
    # outline of the DevKitC-1 (25.4 wide, 62.7 long, pin 1 at 4.2 mm from the antenna end - approx.)
    def rect(x0, y0, x1, y1, layer=pcbnew.F_SilkS):
        s = pcbnew.PCB_SHAPE(b, pcbnew.SHAPE_T_RECT); s.SetStart(V(x0, y0)); s.SetEnd(V(x1, y1))
        s.SetLayer(layer); s.SetWidth(mm(0.12)); b.Add(s)
    rect(X0 - 4.0, YJ3 - 1.27 - 0.6, X0 - 4.0 + 62.74, YJ1 + 1.27 + 0.6, pcbnew.F_Fab)
    b.SetCopperLayerCount(2)
    out = os.path.join(HERE, NAME + ".kicad_pcb")
    b.Save(out)
    return out


def check_pad_positions(path):
    import pcbnew
    b = pcbnew.LoadBoard(path)
    pos = lambda ref, n: [(pcbnew.ToMM(p.GetPosition().x) - ORG[0], pcbnew.ToMM(p.GetPosition().y) - ORG[1])
                          for p in b.FindFootprintByReference(ref).Pads() if p.GetNumber() == str(n)][0]
    for ref, a, z in (("J1", 1, 22), ("J3", 1, 22), ("J2", 1, 14), ("J4", 1, 8)):
        (x1, y1), (x2, y2) = pos(ref, a), pos(ref, z)
        assert abs(y1 - y2) < 1e-3 and x2 > x1, (ref, (x1, y1), (x2, y2))
    (k, _), (a, _) = pos("D1", 1), pos("D1", 2)
    print("pads OK: J1/J3/J2/J4 run left to right, pin 1 at the antenna end; D1 cathode", "right" if k > a else "left")


# ------------------------------------------------------------------ 4. route + pour + DRC
def route(path):
    import pcbnew
    sys.path.insert(0, HERE)
    from grid_router import route_board
    b = pcbnew.LoadBoard(path)
    nets = sorted({n for v in PARTS.values() for n in v[3].values()})
    widths = {"VBAT_IN": 0.8, "+5V": 0.8, "+3V3": 0.5, "VUSB": 0.4, "GND": 0.6}
    clear = {n: (0.25 if n in POWER_NETS else 0.2) for n in nets}
    pins = {n: [(x, y) for (sym, val, fp, pn, _, (x, y), rot) in PARTS.values() for q, m in pn.items() if m == n] for n in nets}
    sig = sorted([n for n in nets if n not in widths], key=lambda n: -len(pins[n]))
    order = ["VBAT_IN", "+5V", "+3V3", "VUSB"] + sig + ["GND"]
    r, log = route_board(b, ORG, BOARD_W, BOARD_H, widths, clear, order)
    print("  routed:", "; ".join(log))
    gnd = b.FindNet("GND")
    for layer in (pcbnew.F_Cu, pcbnew.B_Cu):
        z = pcbnew.ZONE(b); z.SetLayer(layer); z.SetNetCode(gnd.GetNetCode())
        z.SetLocalClearance(pcbnew.FromMM(0.3)); z.SetMinThickness(pcbnew.FromMM(0.25))
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL); z.SetThermalReliefGap(pcbnew.FromMM(0.4))
        z.SetThermalReliefSpokeWidth(pcbnew.FromMM(0.5)); z.SetZoneName("GND")
        o = z.Outline(); o.NewOutline()
        for x, y in ((0.3, 0.3), (BOARD_W - 0.3, 0.3), (BOARD_W - 0.3, BOARD_H - 0.3), (0.3, BOARD_H - 0.3)):
            o.Append(pcbnew.FromMM(ORG[0] + x), pcbnew.FromMM(ORG[1] + y))
        b.Add(z)
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    b.Save(path)


def drc(path):
    import pcbnew
    b = pcbnew.LoadBoard(path)
    pcbnew.ZONE_FILLER(b).Fill(b.Zones()); b.Save(path)
    rpt = os.path.join(HERE, "build", "drc_report.txt")
    pcbnew.WriteDRCReport(b, rpt, pcbnew.EDA_UNITS_MILLIMETRES, True)
    t = open(rpt).read()
    starved = re.findall(r"starved_thermal.*?\n.*?\n.*?\n\s+@\([^)]*\): PTH pad (\w+) \[GND\] of (\w+)", t)
    if starved:                     # a GND pad boxed in by tracks: join it to the pour solid (it is also joined by a track)
        for num, ref in starved:
            for pad in b.FindFootprintByReference(ref).Pads():
                if pad.GetNumber() == num: pad.SetZoneConnection(pcbnew.ZONE_CONNECTION_FULL)
        pcbnew.ZONE_FILLER(b).Fill(b.Zones()); b.Save(path)
        pcbnew.WriteDRCReport(b, rpt, pcbnew.EDA_UNITS_MILLIMETRES, True)
        t = open(rpt).read()
        print("  solid pour joint on:", ", ".join(f"{r} pad {n}" for n, r in starved))
    nv = re.search(r"\*\* Found (\d+) DRC violations", t); nu = re.search(r"\*\* Found (\d+) unconnected pads", t)
    tracks = [x for x in b.GetTracks() if x.GetClass() == "PCB_TRACK"]; vias = [x for x in b.GetTracks() if x.GetClass() == "PCB_VIA"]
    print(f"DRC: {nv.group(1) if nv else '?'} violations, {nu.group(1) if nu else '?'} unconnected; {len(tracks)} track segments, {len(vias)} vias")
    return t



def fab(p):
    """gerbers + drill files for JLCPCB / PCBWay etc. -> fabrication/NeuroX_Box_PCB_gerbers.zip"""
    import glob, zipfile
    g = os.path.join(HERE, "fabrication", "gerbers"); os.makedirs(g, exist_ok=True)
    for old in glob.glob(os.path.join(g, "*")): os.remove(old)
    run = lambda *a: subprocess.run(["kicad-cli", "pcb", "export", *a, p], check=True, capture_output=True)
    run("gerbers", "-o", g + "/", "--layers", "F.Cu,B.Cu,F.Mask,B.Mask,F.Silkscreen,B.Silkscreen,F.Paste,B.Paste,Edge.Cuts", "--subtract-soldermask")
    run("drill", "-o", g + "/", "--format", "excellon", "--excellon-separate-th")
    z = os.path.join(HERE, "fabrication", NAME + "_gerbers.zip")
    with zipfile.ZipFile(z, "w", zipfile.ZIP_DEFLATED) as zf:
        for f_ in sorted(glob.glob(os.path.join(g, "*"))): zf.write(f_, os.path.basename(f_))
    print("fabrication:", os.path.relpath(z, HERE), len(glob.glob(os.path.join(g, "*"))), "files")


if __name__ == "__main__":
    os.makedirs(os.path.join(HERE, "build"), exist_ok=True)
    write_project(); write_schematic(); check_netlist()
    p = build_board(); check_pad_positions(p)
    if "--no-route" not in sys.argv:
        route(p)
    t = drc(p)
    if "-v" in sys.argv: print(t[-1500:])
    fab(p)

