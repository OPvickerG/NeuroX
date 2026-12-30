# NeuroX mini box (battery version)

Flat box for the face-control sender: ESP32-S3, two BioAmp EXG Pills, 0.96" OLED, buzzer, 503035P LiPo, TP4056 charger and an on/off switch. 110 x 72 x 20 mm, about 56 g of PLA. The six electrode wires and CHARGE are at one end, UPLOAD (the S3's USB) at the other.

![box](4_pictures/box.png)

**Not printed yet.** Everything is checked in CAD only, so print the fit card first.

## 1. Parts and sizes

| Part | Must be |
|---|---|
| ESP32-S3 board | 28 mm wide, 57 mm long without the radio module that sticks out, 2 x USB-C |
| BOOT button | middle 28 mm from the USB edge, 9 mm from the nearer long edge |
| RGB light | 18.5 mm from the USB edge, 9 mm from the other long edge |
| OLED board | at most 28 x 28 mm |
| Buzzer | 12 mm round, at most 9.5 mm high, active type |
| Battery | 503035P (5 x 30 x 35 mm). The room takes up to 34 x 46 x 10 mm |
| Charger | TP4056 with USB-C and six pads (IN+, IN-, B+, B-, OUT+, OUT-), 28 x 17 mm |
| Switch | KCD11 mini rocker, 15 x 10.5 mm |
| Small parts | 1N5819 diode, 2 x 10 kΩ, 2-pin JST-PH pair, heat-shrink, 1 mm foam tape, 4 x M3 x 8 |

The original 25.4 mm wide Espressif board does not fit.

## 2. Print (PLA, 0.20 mm, 3 walls, 20 % infill, no supports, no brim)

1. `NeuroX_mini_1_fit_card.3mf`: one colour. Lay the S3 and the OLED face down on it. BOOT, RST and the light must show in their holes, the OLED picture must fill its window, and the switch must fit its hole.
2. `NeuroX_mini_2_box.3mf`: base and lid. AMS: 1 midnight gray, 2 white, 3 blue, 4 red.

STL files are in assembled position. Turn the lid upside down if you use them.

## 3. Charger first

As sold, the TP4056 charges at 1 A. That is too much for this battery and hot enough to soften PLA. **Before a battery touches it, take off the tiny resistor marked 122 and solder 10 kΩ in its place** (about 0.12 A, about 4 hours, up to 9 if the battery really holds 1000 mAh).

## 4. Wire (solder to the pins, jumper plugs do not fit)

| From | To |
|---|---|
| Pill 1 (forehead) OUT | GPIO 1 |
| Pill 2 (temples) OUT | GPIO 4 |
| Both pills VCC, GND | 3V3, GND (never 5V) |
| Buzzer +, - | GPIO 13, GND |
| OLED SDA, SCL | GPIO 8, GPIO 9 |
| OLED VCC, GND | 3V3, GND (read the names on the OLED) |
| TP4056 OUT+ | switch, then 1N5819 (band towards the S3), then 5V on the S3 |
| TP4056 OUT- | GND |
| TP4056 B+, B- | JST-PH socket for the battery |

**Never leave the diode out.** It keeps the 5 V of the UPLOAD port away from the battery.

Test before the battery goes in:

- 3V3-GND, 5V-GND, OUT+ to OUT- and B+ to B- must not beep.
- S3 on a computer, switch on, 10 kΩ held across OUT+ and OUT-: well under 0.5 V there. About 4.5 V means the diode is the wrong way round.
- CHARGE plugged in: about 4.2 V from B+ to B-.
- Measure the polarity of the battery plug. Do not trust the colours.

The buzzer works with sender v14.4. **The OLED stays dark with v14.4**, it needs extra code.

## 5. Close

Boards in, battery on foam tape, OLED in the lid, plug the battery in last, click the lid on, four M3 x 8 screws from below (never longer). Unplug the battery first whenever you open the box.

STOP presses BOOT: short press = stop and lock, hold 1.5 s = calibrate again. The O of NEUROX is the status light.

## Safety

- **No USB cable in any port while the pads are on.** A faulty charger could put mains voltage on them, and switching the box off does not disconnect the pads. Nothing blocks the ports, so this is up to you.
- Charge with the pads off and the box off, on a hard surface, never alone, in bed or above 35 °C. Hot, a smell or a bulge: unplug it and don't use that battery again.
- Never use a swollen or dented battery.
- First test with the wheels off the floor: STOP must turn the light red, and switching the box off must stop the wheels.
- Have someone who knows electronics check the finished box before you wear the pads.
