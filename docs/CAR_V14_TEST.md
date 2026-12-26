# Car firmware v14: test results

Sender `NeuroX_Car_Sender` (ESP32-S3 + 2 BioAmp pills) and receiver `NeuroX_Car_Receiver` (ESP32 + L298N).
**Everything here is simulation and compiling, not real skin.** The signals are fitted to one real recording of the
author (LR2 firmware, 265 gestures, about 9 minutes).

## What the real recording showed

The older "virtual you" bit for 0.7 s and left 0.4 s between double gestures. The real recording is quicker:

| | Older model | Real recording |
|---|---|---|
| Length of a clench | 0.6 – 0.8 s | about **0.25 s** |
| Gap inside a double clench | 0.35 – 0.55 s | mostly **0.1 – 0.25 s** |
| Gap inside a double blink | 0.35 – 0.45 s | mostly **0.15 – 0.35 s** |

On a model with these values the previous firmware (Final) read only about 75 % of the commands. v14 has a new
gesture engine: bites and blinks are two separate live streams, so a quick 2nd one cannot be swallowed.

## Previous firmware against v14

100 sessions each (200 people for "everyone"), sessions and people never used for tuning. Each session: calibration,
18 commands with everyday blinks in between, then 4 minutes of everyday life while locked.

| Virtual person | Final (before) | **v14** |
|---|---|---|
| **Real you** (fitted to the recording) | 75.1 % | **89.9 %** |
| **Everything mixed** (real signals + long / short bites, other day, tired, sweaty, rushed) | 74.2 % | **90.7 %** |
| Older model: exact | 95.9 % | 96.3 % |
| Older model: other days | 96.3 % | 95.7 % |
| Older model: tired | 93.1 % | 93.1 % |
| Older model: sweaty | 94.5 % | 95.7 % |
| Older model: rushed | 95.7 % | 96.6 % |
| 200 people, 11 groups | 92.1 % | 93.1 % |

The original Python tests (`me.py`, `me_full.py`) agree: exact 96.8 %, other days 96.1 %, tired 92.4 %, sweaty 97.8 %,
rushed 96.9 %, real you 92.4 %, with 0 failed unlocks and 0 accidental unlocks.

| | Final (before) | **v14** |
|---|---|---|
| Clench → car moves (real you) | 1.72 s | **1.01 s** |
| Blink → car moves (real you) | 1.23 s | **0.91 s** |
| Failed unlocks, all rows | 16 of 3173 | **2 of 2862** |
| Accidental unlocks, all rows (3600 min locked) | 6 | **1** |
| Moves while locked | 23 | **0** |

What still goes wrong: almost only blinks. An everyday blink is sometimes read as a command (about 8 extra moves
per 100 commands), or a command blink is too soft. Firmer blinks help: if an everyday blink is 45 % of a command
blink instead of 65 %, "real you" goes from 90.7 % to 94.0 % and the extra moves drop from 8 to 3 per 100.

Unlocked and not driving, unwanted moves per minute (real you): talking 1.0, chewing 0, looking around 0.6,
yawning 0.2. After 3 s without a command the car locks, so this only matters for a short time.

## Car receiver

`firmware/NeuroX_Car_Receiver/host_test/run.sh`: 33 checks, 0 failed. They cover: failsafe 0.5 s, a stuck sender
(max 1.5 s per move), waiting for STOP after power-on or a lost link, 0.15 s brake between directions, never both pins of
a motor on, a second NeuroX sender nearby, broken packets, and random radio chaos.

Whole chain (face → sender → radio → receiver → wheels), 1117 moves: all arrive at 0 % and 10 % packet loss,
1115 at 30 %.

## Compiled with the real compiler

| Sketch | Board | esp32 core 2.0.17 | esp32 core 3.0.7 |
|---|---|---|---|
| Sender | ESP32S3 Dev Module | OK | OK (USB CDC on and off) |
| Receiver | ESP32 Dev Module | OK | OK |

Run the tests: `sim/README_SIMULATOR.md`.
