"""Board pictures from the real KiCad layers: green solder mask, gold pads, white silkscreen -> img/
Run after make_box_pcb.py. Needs kicad-cli + rsvg-convert."""
import os, subprocess, io
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
PCB = os.path.join(HERE, "NeuroX_Box_PCB.kicad_pcb")
SVG = os.path.join(HERE, "build", "svg"); IMG = os.path.join(HERE, "img"); os.makedirs(SVG, exist_ok=True); os.makedirs(IMG, exist_ok=True)
PX = 40                                                   # pixels per mm
ORG = (100.0, 80.0)


def layer(name):
    svg = os.path.join(SVG, name + ".svg")
    subprocess.run(["kicad-cli", "pcb", "export", "svg", "-o", svg, "--layers", name, "--exclude-drawing-sheet", "--page-size-mode", "2",
                    "--black-and-white", PCB], check=True, capture_output=True)
    png = subprocess.run(["rsvg-convert", "-d", str(PX * 25.4), "-p", str(PX * 25.4), svg], check=True, capture_output=True).stdout
    im = Image.open(io.BytesIO(png)).convert("RGBA")
    return np.array(im)[:, :, 3] > 100                     # drawn = opaque


def board_mask(edge):
    """inside of the 68 x 50 outline with 2 mm corners (same as make_box_pcb.py)"""
    h, w = edge.shape
    m = Image.new("L", (w, h), 0)
    ox, oy = (w - 68.0 * PX) / 2, (h - 50.0 * PX) / 2
    ImageDraw.Draw(m).rounded_rectangle([ox, oy, ox + 68.0 * PX, oy + 50.0 * PX], radius=2.0 * PX, fill=255)
    return np.array(m) > 0


def holes(shape, x0, y0):
    b = pcbnew.LoadBoard(PCB)
    m = Image.new("L", (shape[1], shape[0]), 0); d = ImageDraw.Draw(m)
    pts = [(p.GetPosition(), p.GetDrillSize().x) for fp in b.GetFootprints() for p in fp.Pads() if p.GetDrillSize().x > 0]
    pts += [(v.GetPosition(), v.GetDrill()) for v in b.GetTracks() if v.GetClass() == "PCB_VIA"]
    for pos, dr in pts:
        x = (pcbnew.ToMM(pos.x) - ORG[0] - x0) * PX; y = (pcbnew.ToMM(pos.y) - ORG[1] - y0) * PX; r = pcbnew.ToMM(dr) / 2 * PX
        d.ellipse([x - r, y - r, x + r, y + r], fill=255)
    return np.array(m) > 0


def side(top=True):
    s = "F" if top else "B"
    cu, mask, silk, edge = layer(f"{s}.Cu"), layer(f"{s}.Mask"), layer(f"{s}.Silkscreen"), layer("Edge.Cuts")
    h, w = edge.shape
    x0, y0 = -(w / PX - 68.0) / 2, -(h / PX - 50.0) / 2      # the svg box is the outline plus half its line width
    brd = board_mask(edge); hole = holes(edge.shape, x0, y0)
    if not top:
        cu, mask, silk, brd, hole, edge = [np.fliplr(a) for a in (cu, mask, silk, brd, hole, edge)]
    img = np.zeros((h, w, 3), float); img[:] = (238, 240, 243)
    img[brd] = (22, 92, 54)                                 # solder mask over bare board
    img[brd & cu] = (40, 128, 74)                           # copper under the mask
    gold = brd & cu & mask
    img[gold] = (214, 176, 84)
    img[brd & mask & ~cu] = (186, 170, 120)                 # bare board where the mask is open
    img[brd & silk & ~mask] = (246, 246, 244)
    img[hole] = (30, 30, 32)
    img[edge] = (12, 40, 24)
    # soft shading so it reads as a physical board
    im = Image.fromarray(img.astype(np.uint8))
    sh = Image.fromarray((brd * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(14))
    canvas = Image.new("RGB", (w + 120, h + 120), (238, 240, 243))
    shadow = Image.new("RGB", sh.size, (150, 155, 165))
    canvas.paste(shadow, (68, 74), sh)
    canvas.paste(im, (60, 60), Image.fromarray((brd * 255).astype(np.uint8)))
    return canvas


if __name__ == "__main__":
    t, b = side(True), side(False)
    f = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 54)
    f2 = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 34)
    W = t.width + b.width + 60
    sheet = Image.new("RGB", (W, t.height + 210), (238, 240, 243)); d = ImageDraw.Draw(sheet)
    d.text((60, 40), "NeuroX box main board v3.1  -  68 x 50 mm, 2 layers, all through-hole", fill=(22, 26, 34), font=f)
    sheet.paste(t, (0, 150)); sheet.paste(b, (t.width + 60, 150))
    d.text((70, 150 + t.height - 40), "TOP: ESP32-S3-DevKitC-1 plugs into the two long sockets", fill=(60, 66, 78), font=f2)
    d.text((t.width + 130, 150 + t.height - 40), "BOTTOM (seen from below)", fill=(60, 66, 78), font=f2)
    sheet.save(os.path.join(IMG, "NeuroX_Box_PCB_top_bottom.png")); t.save(os.path.join(IMG, "NeuroX_Box_PCB_top.png"))
    # schematic
    subprocess.run(["kicad-cli", "sch", "export", "svg", "-o", SVG, "--exclude-drawing-sheet", os.path.join(HERE, "NeuroX_Box_PCB.kicad_sch")],
                   check=True, capture_output=True)
    png = subprocess.run(["rsvg-convert", "-z", "4", "-b", "white", os.path.join(SVG, "NeuroX_Box_PCB.svg")], check=True, capture_output=True).stdout
    sc = Image.open(io.BytesIO(png)).convert("RGB")
    fr = 80; ImageDraw.Draw(sc).rectangle([0, 0, sc.width, sc.height], outline="white", width=fr)   # drop the page frame
    bbox = Image.eval(sc.convert("L"), lambda v: 255 if v < 160 else 0).getbbox()                    # crop to the drawing; sc = sc.crop((bbox[0] - 40, bbox[1] - 40, bbox[2] + 40, bbox[3] + 40))
    sc.save(os.path.join(IMG, "NeuroX_Box_PCB_schematic.png")); print("saved", t.size, sc.size)
