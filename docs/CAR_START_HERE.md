# NeuroX car: start here

Only two boards: **ESP32-S3 + 2 BioAmp pills** on you, **ESP32 + L298N** on the car. They talk over ESP-NOW.

## 1. Wiring

| On you (ESP32-S3) | |
|---|---|
| Pill 1 OUT → **GPIO 1** | electrodes: forehead centre + just above the nose |
| Pill 2 OUT → **GPIO 4** | electrodes: left temple + right temple |
| both pills VCC → **3V3**, GND → **GND** | REF of each pill → bone behind the ear |

| On the car (ESP32 Dev Module) | |
|---|---|
| GPIO 19 → IN1, GPIO 18 → IN2 | left motors |
| GPIO 5 → IN3, GPIO 21 → IN4 | right motors |
| ENA + ENB jumpers on, all GND together | L298N 5V → ESP32 VIN |

**Tape the electrode cables down** (cheek, shirt collar). A pulled cable looks like a bite to the electronics.

**Safety: while the electrodes are on you, power the S3 from a power bank, or from a laptop that is NOT plugged into its charger.**

## 2. Upload

| Sketch | Board in Arduino IDE |
|---|---|
| `firmware/NeuroX_Car_Sender/NeuroX_Car_Sender.ino` | ESP32S3 Dev Module |
| `firmware/NeuroX_Car_Receiver/NeuroX_Car_Receiver.ino` | ESP32 Dev Module |

**The S3 sketch (v14.1 or newer) needs the car sketch v14.1 or newer.** No extra library. Core esp32 2.0.17 and 3.0.7 are both checked with the real compiler.
Serial Monitor: 115200. If it stays empty on the S3, change *Tools → USB CDC On Boot*.

## 3. First test without electrodes

1. Lift the car so the wheels are free. Switch the car on: its blue light blinks slowly.
2. Switch the S3 on: the car's light stays on (connected).
3. Wait for `signals are running`, then type `f`, `b`, `l`, `r` in the S3 Serial Monitor. Each makes one short move.
4. Wrong direction? Type `1` (left), `2` (right) or `3` (swap sides) in the **car's** Serial Monitor. It is saved.

## 4. Every start (about 45 s)

| Light on the S3 | Do this |
|---|---|
| dim white | sit still |
| **blue** (5×) | one FIRM blink |
| **purple** (5×) | one bite, then relax |
| **cyan** (2×) | close your eyes firmly, count to 4, open |
| **red** | ready, but locked |
| any color **blinking** | the car does not answer: off, too far, or the old sketch is on it |

Close your eyes firmly for 3 s → **green** → drive. After 3 s without a command it locks again.

| You | Car |
|---|---|
| 1 clench | forward |
| 2 clenches | right |
| 1 firm blink | back |
| 2 firm blinks | left |

**Blink clearly firmer than normal.** That is the biggest thing you can do for accuracy.
BOOT button on the S3: short = stop + lock, hold 1.5 s = calibrate again.
Battery swap? A short press during calibration skips it and uses your saved one.
If an electrode comes off, the car stops and locks. Press it back on, then unlock again.

## 5. If something is wrong

| Problem | Do this |
|---|---|
| Normal blinks move the car | type `+` once or twice (it is saved, `0` = back to normal), or calibrate again with firmer blinks |
| Car drives when you move your head | the temple cable moves: tape it down |
| `ignored: the signal hit its limit (cable moved?)` | the same |
| Your blinks are ignored | type `-`, or press the forehead pads on |
| Clenches are ignored | type `j`, or move the temple pads onto the muscle that bulges when you bite |
| `very noisy` / `muscle signal stays high` | press the pads on, new gel, unplug the charger |
| No RGB light | set `PIN_RGB` to 38 at the top of the sketch (some boards) |
| Car stops by itself while driving | radio lost for 0.5 s: move closer, check the car battery |
| `[STAT]` shows many % lost (exhibition hall) | set `ESPNOW_CHANNEL` to 6 or 11 at the top of BOTH sketches |
| `[AUTO] waiting: ... electrode is off` | press that pad on; it goes on by itself |

## 6. Make it even more you

Calibrate first. Then type `x` in the S3 Serial Monitor (115200) and do this slowly, about 2 minutes:

1. sit still for 20 s, blink normally
2. 10 firm blinks, 10 clenches, 5 double blinks, 5 double clenches (2 to 3 s between them)
3. talk for 10 s, chew for 10 s
4. tap the temple cable, then the forehead cable
5. last: pull one temple pad off

Type `x` again to stop. If `the serial port was too slow` shows up, some lines are missing: do it again.
Copy the whole text into a file. The simulator can replay it (`REPLAY=file`), so the levels can be tuned on your real signal.

## 7. Before a demo (wheels in the air, S3 on a power bank or a laptop that is not charging)

| Do this | It should |
|---|---|
| Switch both on | S3 light steady, not blinking. `[STAT]` says `car OK` with about 0 % lost, also at the distance of your demo |
| Calibrate, unlock, try each command 5 times | the right move, about 9 of 10 |
| Unlock, pull the forehead pad off | `STOP`, locked. Press it on, unlock again: works |
| Unlock, pull a temple pad off | the same (if your clench is read from the forehead, it only prints a warning) |
| Switch the S3 off while the car drives | the car stops within about half a second |
| Switch the S3 off and on, short press on BOOT | skips the calibration, your saved one works |

A pad counts as off when its signal hits the end of the range or hums strongly. A pad that only floats quietly may not
be noticed. If the car does not lock in the two pad tests, make a recording (section 6) of exactly that.
