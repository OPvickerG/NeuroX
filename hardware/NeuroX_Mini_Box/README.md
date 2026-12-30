# NeuroX mini box

Slim box for the face-control sender: ESP32-S3, two BioAmp EXG Pills, 0.96" OLED and buzzer. The six electrode wires leave through one end, USB-C is at the other. 110 x 34 x 20 mm, about 30 g of PLA. No battery inside: it runs from a power bank.

![box](4_pictures/box.png)

**Not printed yet.** Everything is checked in CAD only, so print the fit card first.

## 1. Measure

| Part | Must be |
|---|---|
| ESP32-S3 board | 28 mm wide, 57 mm long without the radio module that sticks out, 2 x USB-C |
| BOOT button | middle 28 mm from the USB edge, 9 mm from the nearer long edge |
| RGB light | 18.5 mm from the USB edge, 9 mm from the other long edge |
| OLED board | at most 28 x 28 mm |
| Buzzer | 12 mm round, at most 9.5 mm high, active type |
| Electrode wire | at most 2 mm thick |

The original 25.4 mm wide Espressif board does not fit.

## 2. Print (PLA, 0.20 mm, 3 walls, 20 % infill, no supports, no brim)

1. `NeuroX_mini_1_fit_card.3mf`: one colour, 5 g. Lay both boards face down on it. BOOT, RST and the light must show in their holes, and the OLED picture must fill its window.
2. `NeuroX_mini_2_box.3mf`: base and lid. AMS: 1 midnight gray, 2 white, 3 blue, 4 red.

STL files are in assembled position. Turn the lid upside down if you use them.

## 3. Wire (solder to the pins, jumper plugs do not fit)

| From | To the ESP32-S3 |
|---|---|
| Pill 1 (forehead) OUT | GPIO 1 |
| Pill 2 (temples) OUT | GPIO 4 |
| Both pills VCC, GND | 3V3, GND (never 5V) |
| Buzzer +, - | GPIO 13, GND |
| OLED SDA, SCL | GPIO 8, GPIO 9 |
| OLED VCC, GND | 3V3, GND (read the names on the OLED, some are swapped) |

Tape over the buzzer and OLED joints. Before the first power-up, 3V3-GND and 5V-GND must not beep on the multimeter.

The buzzer works with sender v14.4. **The OLED stays dark with v14.4**, it needs extra code.

## 4. Close

Buzzer in its nest, pills chip side down with the cables plugged in, six wires in the grooves, board in, OLED in the lid, click the lid on, two M3 x 8 screws from below.

STOP presses BOOT: short press = stop and lock, hold 1.5 s = calibrate again. The O of NEUROX is the status light.

## Safety

- With the pads on: power bank only, not charging and not connected to anything else.
- Pads off before you plug in any other cable, also for uploading code.
- First test with the wheels off the floor: STOP must turn the light red, and pulling the USB cable must stop the wheels.
- Have someone who knows electronics check the finished box before you wear the pads.
