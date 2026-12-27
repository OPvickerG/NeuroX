# Car firmware v14: test results

*S3 v14.4 and car v14.2 (27 Dec 2026): both changed, upload both. See "S3 v14.4 + car v14.2: our own review of both sketches" at the end.*

*v14.3 (27 Dec 2026): sender only, the car sketch stays v14.1. See "v14.3: third review" at the end.*

*v14.2 (27 Dec 2026): sender only. See "v14.2: second review" below.*

*v14.1 (26 Dec 2026): driving is the same as v14.0, faults are handled much better. See "v14.1: outside review" below.*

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

`firmware/NeuroX_Car_Receiver/host_test/run.sh`: 44 checks, 0 failed, with both settings of `OLD_SENDERS`. They cover: failsafe 0.5 s, a stuck sender
(max 1.5 s per move), waiting for STOP after power-on or a lost link, 0.15 s brake between directions, never both pins of
a motor on, a second NeuroX sender or the wheelchair box nearby, broken packets, and random radio chaos.

Whole chain (face → sender → radio → receiver → wheels), 1117 moves: all arrive at 0 % and 10 % packet loss,
1115 at 30 %.

## Compiled with the real compiler

| Sketch | Board | core 2.0.17 | core 3.0.7 | core 3.3.13 | core 4.0.0 (Nov 2026) |
|---|---|---|---|---|---|
| Sender v14.4 (USB CDC on and off) | ESP32S3 Dev Module | OK | OK | OK | OK |
| Receiver v14.2 | ESP32 Dev Module | OK | OK | OK | OK |

12 builds, 0 warnings. The S3 sketch only writes to the serial port what fits into its buffer, so it never waits for a laptop.

Run the tests: `sim/README_SIMULATOR.md`.

## v14.1: outside review

A code review listed 14 points. Each one was checked in the code, and the serious ones were reproduced in the simulator
with pads falling off, mains hum and electrical glitches (`sim/faults.py`, `sim/checks.py`).

| Test (10 virtual sessions each) | v14.0 | **v14.1** |
|---|---|---|
| Temple pad off while driving; squinting, frowning, blinking for 200 s: wrong FORWARD / RIGHT moves | 42 | **0** (stops and locks) |
| Forehead pad picks up hum while relaxing in calibration: a bite can unlock the car afterwards | 8 of 10 | **0 of 10** |
| 7 s glitch on the temples: time until clenches work again | 20 s (worst 25 s) | **2 s (worst 5 s)** |
| Pad off at power-on for 25 s: told what is wrong, good calibration after | 0 / 9 of 10 | **10 / 10 of 10** |
| 150 random bit errors in the saved calibration: accepted | 136 | **0** |

Driving, 100 new sessions per row (200 people for the last), v14.0 → v14.1: real you 91.2 → 91.2 %, everything mixed
91.6 → 91.4 %, exact 96.2 → 96.3 %, other days 96.2 → 96.2 %, tired 93.6 → 93.5 %, sweaty 95.6 → 95.6 %, rushed
96.2 → 96.3 %, 200 people 92.3 → 92.4 %. Accidental unlocks: 0 in 3600 minutes.

| Point | Verdict | What was done |
|---|---|---|
| F-01 temple pad off | **Real, serious** | Stops, locks, tells you, resets the temple filters when the pad is back. No unlocking with a pad off. |
| F-02 bad samples in calibration | **Real** | Calibration waits until the pad is back and repeats that step; clipped moments never count |
| F-03 radio | Partly | The car now answers twice a second with the real packet loss; packets carry a device tag and a check byte. Broadcast stays: every new command goes out 3 times and then every 25 ms, 840 of 841 moves arrive at 30 % loss. The Wi-Fi radio already drops damaged frames, and the car already listens to one sender only. |
| F-04 deaf after a glitch | **Real** | Only the stuck channel, only for seconds |
| F-05 noise readiness | Real, small | Fixed |
| F-06 dead code | Real, no effect | Removed. Not changed to grow with the squeeze: that would make unlocking harder. |
| F-07 blink level keys | Real | Fixed: very soft blinks really count after pressing `-` |
| F-08 clock race | Real, tiny | One clock reading per loop |
| F-09 saved data | Real | Checksum, range check of every value, read-only open |
| F-10 pop filter / rails | Half | Clipping is now counted per reading. The pop filter stays at 500: it does touch 8 % of the samples of a strong bite, but 800 or 1500 gave no better driving. |
| F-11 lost recording lines | Real | Sample numbers + loss report; the replay fills gaps |
| F-12 usability | Real | Levels are saved; a short BOOT press skips calibration (battery swap); "NOT saved" is said clearly |
| F-13 one file, RAM | Not changed | One file is easier to upload, RAM use is 28 %, and the simulator already tests the whole file |
| F-14 small items | Mostly real | Fixed, except the light function: the review says it exists since core 3.0.0, it is 3.0.5, so the old check was right |

## v14.2: second review

A second review of v14.1 listed 12 points. Chaos tests of our own found three more problems, two of them worse than
anything in the review. Tests: `sim/review2.py`, `sim/fuzz.py`.

| Test | v14.1 | **v14.2** |
|---|---|---|
| **Found by us:** temple cable bumped while unlocked (80 bumps that hit the end of the range): unwanted moves | 80 | **2** |
| **Found by us:** hard bite that throws the forehead signal off its end: still drives | 0 of 80 | **80 of 80** |
| **Found by us:** strong pull on the forehead cable (jump of 1000 or more), read as a blink | 20 of 20 | **1 of 20** |
| Cable moved during the clench step: measured bite strength, compared with a clean calibration | up to 3.9 x | **0.9 - 1.2 x** |
| Calibration started again half-way, then skipped: saved values are back | 0 of 10 | **10 of 10** |
| Board on for more than 24.9 days: commands right | 138 of 540 | **488 of 540** (normal: 493) |

Chaos: 460 random sessions with gestures, keys, buttons, loose pads, cables, glitches, slow serial and clock overflows, with
memory checking on: 0 crashes, 0 moves while locked, 0 moves that were too long.

Driving is exactly the same as v14.1 in all 900 new sessions (real you 90.8 %, everything mixed 88.8 %, exact 96.2 %,
other days 96.0 %, tired 93.6 %, sweaty 95.4 %, rushed 96.1 %, 200 people 91.4 %).

| Point | Verdict | What was done |
|---|---|---|
| 01 last eye-step try | **Real**, small effect | Too few relaxed samples: the level comes from the "sit still" step. Too few squeeze samples: unlock by bite. |
| 02 clips in the clench step | **Real** | That bite is asked again; clipped moments never count |
| 03 race between the two cores | Real, tiny | Time stamp is read first |
| 04 temple pad and forehead clench | **Real**, rare setup | The pad is needed for unlocking too |
| 05 calibration restarted half-way | **Real** | The saved values are kept |
| 06 own blink / clench levels after calibration | Not changed | It calibrates at every power-on, so resetting them would mean they are never kept. It now tells you when they are on (`0` = normal). |
| 07 hidden bytes in the checksum | Harmless | The same bytes are saved and checked, so it can never fail. Made explicit anyway. |
| 08 stuck-signal message | Real, small | Right name, always has an effect |
| 09 two senders, one car | **Wrong** | The car already locks to the first sender it hears (`host_test/run.sh`, check 9). The review only saw the sender. |
| 10 limits need real measurements | Right | Needs a recording from the real pills (key `x`) |
| 11 light brightness over 127 | Real | Fixed |
| 12 small items | Real | Wording, help text and the 24.9-day clock |

Still open: a jerk on the temple cable that is big (about 0.8 V) but does not reach the end of the range looks like a
bite and can give one short forward move. Taping the cables down is the best protection.

## v14.3: third review

A third review of v14.2 listed 7 points. All were tried on v14.2 first. Tests: `sim/review3.py`.

| Test | v14.2 | **v14.3** |
|---|---|---|
| Unwanted moves when the signal is cut off right at the peak of a soft blink | 15 of 120 | **4 of 120** |
| - of a cable jerk | 52 of 120 | **4 of 120** |
| - of a firm blink (that blink is spoiled, so nothing should come) | 43 of 120 | **4 of 120** |
| - with nothing else going on (background) | 2 of 120 | **2 of 120** |
| A real blink 0.8 s after a cut-off moment still counts | 90 of 96 | **90 of 96** |
| Forehead cut off at every calibration bite: measured forehead strength, compared with a clean calibration | 2.1 - 3.6 x | **0.6 - 1.1 x** |
| Clench read from the forehead, temple pad comes off during the unlock squeeze: opens while the eyes are still squeezed | 11 of 11 | **0 of 11** |
| New board, calibration skipped, very hard blinks: counted | 1 of 5 | **5 of 5** |
| A spike every 0.5 s in the blink step: time until the next prompt | 56 s | **11 s** |

Driving is the same as v14.2 in all 710 new sessions, run with both versions (real you 89.8 %, everything mixed 90.2 %,
exact 96.5 %, other days 97.2 %, tired 93.9 %, sweaty 96.9 %, rushed 96.8 %, 150 people 92.6 %). Chaos: 300 new random
sessions with memory checking on, 0 problems. Among the 150 strangers there were 2 unwanted unlocks, with both versions.

| Point | Verdict | What was done |
|---|---|---|
| 01 ghost blink after a cut-off moment | **Real**, the important one | The blink search starts again after the pause |
| 02 forehead cut off in the clench step | **Real**, small effect | Asked again (2 extra tries), cut-off moments never raise the value |
| 03 temple pad and unlocking | **Real**, rare setup | The pad counts as needed whenever unlocking uses it |
| 04 "saved" although it was not | **Real** | It says so when the flash cannot be written |
| 05 blink size limit without calibration | **Real** | The limit is only used after a calibration, and it prints when a signal is ignored |
| 06 blink step hangs with spikes | **Real** | After 8 s it says what is wrong and asks again |
| 07 small items | Partly | Both values are printed when both signals are stuck. Two senders on one car is still **wrong**: the car locks to the first one it hears. The limits need a recording from the real pills (key `x`). |

## Fourth review: v14.3 stays as it is

It found no real problem, only two small notes in the calibration. Both were built into a trial copy and compared (`sim/review4.py`):

| Note | Verdict | Test |
|---|---|---|
| V143-01 temples and forehead share one counter for repeated bites | True, no effect on driving | Temple cut off at 2 bites, then the forehead at every bite: 192 of 192 clenches drive with v14.3, 192 of 192 with the change. The change only asks for 2 more bites. |
| V143-02 edge case when the signal is cut off about 31 ms after the prompt | True, no effect | 72 calibrations: exactly the same numbers |

So the sketch was not changed. The review's hardware checklist is in `docs/CAR_START_HERE.md` (section 7), with three corrections:
2 minutes of recording instead of 20 - 30 s, `txLost` is not shown on screen (look for `the serial port was too slow`), and a pad that
only floats quietly may not be noticed.

## S3 v14.4 + car v14.2: our own review of both sketches

The four reviews before only read the S3 sketch. This time both were read line by line, and tested in situations no earlier test had:
the wheelchair box on the same air, things that change **after** the calibration, electrodes the wrong way round, mistakes during the
calibration, and both real sketches talking to each other in one program (`sim/pair.py`).

**Car sketch**

| Situation (box = wheelchair box, switched on near the car) | v14.1 | **v14.2** |
|---|---|---|
| Box on first, then the car, then the S3: your FORWARD | car does not move | **drives** |
| S3 off for 10 s (battery swap) while the box is on, then on again | car does not move any more | **drives** |
| S3 off, somebody drives the wheelchair | **the car drives too** | stands still |

The box and the older NeuroX_Final_Sender send the same kind of packets as the first car version. The car now listens only to the S3 car
sketch. `OLD_SENDERS = true` brings the others back, and then the S3 always has priority.

**S3 sketch** (real you, right commands out of 100: clench / 2 clenches / blink / 2 blinks)

| Changes after the calibration | v14.3 | **v14.4** |
|---|---|---|
| Nothing | 98 / 100 / 86 / 91 | 98 / 100 / 86 / 91 |
| Teeth lightly pressed together (20 % of a bite) | 28 / 34 / 35 / 41, about half of the misses without any message | **98 / 98 / 86 / 91** |
| Teeth pressed together (30 %) | 15 / 15 / 26 / 20 | **85 / 81 / 81 / 86** |
| Pads three times as noisy | 13 / 5 / 33 / 30 | **93 / 98 / 84 / 89** |
| Mains hum of +-600 appears | 9 / 8 / 81 / 86 | **98 / 100 / 86 / 91** |

| Other situations | v14.3 | **v14.4** |
|---|---|---|
| Mains hum of +-350 from the start | 35 % right | **88 %** |
| Mains hum of +-1000 from the start | half of the calibrations fail at +-450 already | **91 %** |
| The two forehead electrodes swapped | 69 % right, half of the single blinks turn left | **91 %**, noticed in 140 of 140 calibrations |
| Unlocking with a light frown (20 % of your squeeze) | 0 of 32 | **31 of 32** |
| Unlocking with a strong frown (35 % / 50 %) | 0 / 0 of 32 | **28 / 24 of 32** |
| 40 % of the calibration prompts answered wrongly (twice, late, other gesture, not at all) | 92 % right | 93 % |

| What was done | Why it happened |
|---|---|
| Steady tension lifts the levels (the lowest value of the last second; talking and chewing have gaps, so they do not count) | A tense jaw looked like talking: everything was ignored |
| The limit for electrode pops follows the hum | It cut into the hum itself and made noise out of it |
| The blink step sees which way round the forehead electrodes are and turns the signal around | A blink upside down looks like two blinks |
| The unlock level is lifted by a frown that is already there | The frown itself had started the 3 seconds, so closing the eyes was not seen any more |
| A clench only counts if the jaw is quiet again after it | Start of a yawn |
| An ignored clench now says why (too soft, jaw busy, signal stays high) | About half of the misses with a tense jaw had no message |

Normal driving is the same in 540 new sessions with both versions (v14.3 -> v14.4: real you 89.6 -> 89.7 %, everything mixed 89.8 -> 89.7,
exact 96.6 -> 96.7, other days 95.9 -> 96.3, tired 94.1 -> 94.4, sweaty 96.6 -> 96.6, rushed 97.4 -> 97.1, 120 people 93.0 -> 93.5).
0 unwanted unlocks and 0 moves while locked in 36 hours of everyday life. Chaos: 200 random sessions with memory checking, 0 problems.

Still true: a frown almost as strong as your squeeze can unlock together with a held bite, a big jerk on the temple cable can give one
short move, and yawning while unlocked can give a move (4 in 12 minutes of non-stop yawning, 3 before).
**Everything here is simulation and compiling, not real skin.** The next step is a recording from the real pills (`docs/CAR_START_HERE.md`, section 6).
