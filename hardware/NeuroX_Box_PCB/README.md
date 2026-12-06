# NeuroX box main board (KiCad PCB)

The 68 × 50 mm perfboard from the box, made into a real 2-layer PCB. Same circuit, same pins, same 4 M2 standoffs in the box, so nothing else changes.

![top and bottom](img/NeuroX_Box_PCB_top_bottom.png)

| | |
|---|---|
| Size | 68 × 50 mm, 1.6 mm FR4, 2 layers, GND pour on both sides |
| Parts | all through-hole, easy to hand-solder |
| Checks | schematic netlist = design list (69 pins, 23 nets); DRC **0 errors, 0 unconnected** ([`build/drc_report.txt`](build/drc_report.txt)) |
| Firmware | `firmware/NeuroX_Box_UI` as it is: STOP on GPIO 38, battery sense GPIO 2, USB sense GPIO 21 |

## Files
- `NeuroX_Box_PCB.kicad_pro` / `.kicad_sch` / `.kicad_pcb`: open the `.kicad_pro` in KiCad 7 or newer.
- `fabrication/NeuroX_Box_PCB_gerbers.zip`: upload this to JLCPCB, PCBWay etc. (2 layers, 1.6 mm, any colour). At JLCPCB it's $2 for 5 boards, plus shipping.
- `img/`: board top + bottom, schematic.
- `make_box_pcb.py`: makes the schematic and board from one list of parts and nets, checks the netlist, routes (`grid_router.py`), pours GND, runs DRC and writes the gerbers. `render_pcb.py` draws the pictures.

## What goes where
| Ref | Part | Connects to |
|---|---|---|
| J1, J3 | 2 × 1×22 female socket, 2.54 mm | **ESP32-S3-DevKitC-1**, pin 1 at the antenna end (left), USB at the right wall |
| J2 | 1×14 male header | 2.8" screen (VCC GND CS RST DC SDI SCK LED SDO T_CLK T_CS T_DIN T_DO T_IRQ). SDO is left open. |
| J4 | 1×8 male header | buttons: OK, LEFT, NEW, STOP, each with its own G |
| J5 | 1×2 male header | buzzer |
| J6 | 1×4 male header | MPU-6050: 3V3, G, SCL, SDA |
| J7 | 1×3 male header | BAT = rocker output (from the TP4056), G, VUSB = TP4056 USB 5 V |
| D1 | 1N5819 | BAT -> DevKitC 5V pin (band = K, towards the right) |
| C2 | 100 µF electrolytic | across BAT (+ on the square pad) |
| R1, R2, C1 | 100k, 100k, 100 nF | battery sense: BAT/2 -> GPIO 2 |
| R3, R4 | 100k, 150k | USB sense: 5 V -> 3.0 V -> GPIO 21 |

## Build
1. Solder the low parts first: R1–R4, C1, D1 (band to the right, at the K), then C2 (long leg in the square pad).
2. Solder the headers J2, J4–J7, then the two 1×22 sockets J1 and J3. They must stand straight up: plug the DevKitC-1 in while you solder them.
3. Before plugging the DevKitC in: battery on, measure about 3.9 V between the DevKitC socket pins 5V (J1 pin 21) and GND, and 3V3 not shorted to GND.
4. Plug the DevKitC-1 in (antenna to the left), screw the board onto the 4 standoffs with 4 × M2×6.

R1–R4 and C1 sit under the DevKitC. The sockets lift it about 8.5 mm, so lay the resistors flat and keep the 100 nF disc low.

The socket rows are 22.86 mm apart (9 holes), the same as your perfboard. If your DevKitC-1 does not drop straight into both sockets, measure its pin rows first.
