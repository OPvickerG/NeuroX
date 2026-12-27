/*
 * =============================================================================
 *  NeuroX_Car_Sender.ino  -  v14.4  -  ESP32-S3 + 2 x BioAmp EXG Pill -> RC car
 *
 *  ONLY THIS HARDWARE: ESP32-S3 board, 2 BioAmp EXG Pills, electrodes.
 *  No screen, no buttons, no buzzer, no other sensor.
 *
 *  WIRING
 *    Pill 1 OUT -> GPIO 1   electrodes: forehead centre + just above the nose
 *    Pill 2 OUT -> GPIO 4   electrodes: left temple + right temple
 *    Both pills: VCC -> 3V3, GND -> GND, REF -> behind the ear (bone)
 *    (optional) passive or active buzzer: + -> GPIO 13, - -> GND
 *
 *  HOW TO DRIVE
 *    1 clench       -> FORWARD
 *    2 clenches     -> TURN RIGHT
 *    1 firm blink   -> REVERSE
 *    2 firm blinks  -> TURN LEFT
 *    Everyday (soft) blinks, talking and chewing are ignored.
 *
 *  POWER ON (about 40 s, the car cannot move)
 *    Look at the Serial Monitor (115200) or at the RGB light on the board:
 *      dim white    sit still
 *      BLUE         blink once, firmly          (5 times)
 *      PURPLE       clench once, then relax     (5 times)
 *      CYAN         close your eyes firmly, count to 4, open  (2 times)
 *      RED          ready but LOCKED
 *      any color BLINKING = the car does not answer (off, too far, or old sketch on it)
 *    UNLOCK: close your eyes firmly for 3 s. GREEN = drive.
 *    3 s without a command -> LOCKED (red) again.
 *    BOOT button: short press = STOP + LOCK, hold 1.5 s = calibrate again.
 *    During calibration a short press skips it and uses your saved calibration.
 *    An electrode comes off -> the car stops and locks until it is back on.
 *
 *  The car runs NeuroX_Car_Receiver.ino v14.2 or newer (ESP32 Dev Module + L298N).
 *  Radio: ESP-NOW broadcast, { 'N', 'X', cmd, seq, 'C', check }, cmd = 'F' 'R' '<' '>' 'S'.
 *         'C' = for the car only: the wheelchair ignores it. Repeated every 80 ms; the car
 *         stops by itself when it hears nothing for 0.5 s, and it answers twice a second.
 *
 *  Arduino IDE: board "ESP32S3 Dev Module", core 2.0.x or 3.x, no extra library.
 *  Serial Monitor empty? Tools -> USB CDC On Boot: "Enabled" for the USB port,
 *  "Disabled" for the UART/COM port.
 *
 *  KEYS (Serial Monitor): h help | a calibrate again | k skip calibration and use
 *    the saved one | o lock / unlock | f b l r test the car | s stop | [ ] turn
 *    time -/+ | + - blink harder / softer | j J clench softer / harder | 0 both normal | p plotter
 *    x record the raw signal (to test and tune on your real signal later)
 * =============================================================================
 */
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_system.h>
#include <Preferences.h>
#include <math.h>
#include <algorithm>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#if __has_include(<esp_arduino_version.h>)
#include <esp_arduino_version.h>
#endif

// =============================================================================
// 1. SETTINGS YOU MAY CHANGE
// =============================================================================
static const bool     SAFETY_LOCK        = true;   // false = no 3 s eye squeeze needed, always ready to drive
static const uint32_t RELOCK_MS          = 3000;   // no command for this long -> LOCKED
static const uint32_t DRIVE_PULSE_MS     = 420;    // length of one FORWARD / REVERSE move
static const uint32_t TURN_PULSE_MS      = 300;    // length of one turn (keys [ and ] change and save it)
static const uint8_t  PIN_FOREHEAD       = 1;
static const uint8_t  PIN_TEMPLES        = 4;
static const uint8_t  PIN_BOOT           = 0;
static const uint8_t  PIN_RGB            = 48;     // RGB light on the board (48 on most S3 boards, 38 on DevKitC-1 v1.1)
static const uint8_t  PIN_BUZZER         = 13;     // optional
static const uint8_t  RGB_LEVEL          = 24;     // brightness 0..255 (low = less electrical noise)
static const uint8_t  ESPNOW_CHANNEL     = 1;      // crowded Wi-Fi (exhibition hall)? Use 6 or 11 here AND in the car sketch

// =============================================================================
// 2. RADIO (must match the car)
// =============================================================================
static const uint8_t  BROADCAST_MAC[6]   = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static const uint32_t HEARTBEAT_MS       = 80;     // repeat the current command (car failsafe: 500 ms)
static const uint32_t FAST_BEAT_MS       = 25;     // ... faster for the first 250 ms after a change
static const uint32_t FAST_BEAT_SPAN     = 250;
static const uint8_t  RADIO_REPEATS      = 2;      // a new command goes out 3 times, 4 ms apart
static const int8_t   RADIO_TX_QDBM      = 60;     // 15 dBm
static const uint32_t CAR_SILENT_MS      = 2000;   // no answer from the car for this long = not connected

struct __attribute__((packed)) CarPacket { uint8_t magic0, magic1, cmd, seq, device, check; };
struct __attribute__((packed)) CarAnswer { uint8_t magic0, magic1, lossPct, cmd, tag0, tag1; };   // 'N' 'K' ... tag = last 2 bytes of this board's address

// =============================================================================
// 3. SIGNAL PROCESSING CONSTANTS
// =============================================================================
static const uint32_t FS_HZ              = 256;
static const float    FS_F               = 256.0f;
static const uint32_t TICK_BASE_US       = 1000000UL / FS_HZ;    // 3906 us + 1 us every 4th tick = exactly 256 Hz
static const uint32_t TICK_FRAC_NUM      = 1000000UL % FS_HZ;
static const uint32_t RESYNC_LATE_US     = 2UL * TICK_BASE_US;
static const uint8_t  ADC_OVERSAMPLE     = 4;
static const float    RAIL_LOW           = 16.0f;
static const float    RAIL_HIGH          = 4079.0f;
static const double   DSP_PI             = 3.14159265358979323846;
static const float    EMG_POP_REJECT     = 500.0f; // a jump bigger than this is an electrode pop, not muscle ...
static const float    EMG_POP_HUM        = 4.0f;   // ... or, with a lot of mains hum, bigger than 4 x the usual swing
static const double   EYE_HP_HZ          = 0.35;   // slower than this = electrode drift
static const uint16_t BOOT_SAMPLES       = 256;    // 1 s
static const uint16_t CAL_SAMPLES        = 512;    // 2 s
static const uint16_t WARM_SAMPLES       = 512;    // 2 s

// =============================================================================
// 4. GESTURE CONSTANTS (tuned on a real recording + 5 virtual-you models + 200 virtual people)
// =============================================================================
// ---- blink ----
static const float    BLINK_FIRM         = 0.70f;  // a command blink is at least this part of your calibration blink
static const float    BLINK_NOISE_K      = 1.5f;   // room for eye noise when judging a blink
static const float    BLINK_SPLIT        = 0.38f;  // once your everyday blinks are known: limit between them and your firm ones
static const float    BLINK_FIRM_2ND     = 0.62f;  // 2nd blink of a double blink
static const float    BLINK_UNEVEN       = 0.60f;  // 1st blink smaller than this part of the 2nd = it was an everyday blink
static const uint32_t QUICK_PAIR_MS      = 300;    // two blinks this close together are always meant as a pair (x your blink speed) ...
static const float    QUICK_PAIR_MIN     = 0.50f;  // ... if both reach this part of your blink
static const float    QUICK_UNEVEN       = 0.50f;  // ... and the 1st is not much smaller than the 2nd (that is an everyday blink + a command)
static const float    QUICK_PEAK_MIN     = 0.50f;  // a 2nd blink peaks at least this high (part of your normal peak)
static const float    SECOND_FALL_MIN    = 0.30f;  // ... or falls at least this far
static const float    BLINK_W            = 0.75f;  // blink size = 75 % closing half + 25 % opening half
// some blinks show almost only the opening half: down and straight back up, with a low peak before it
static const float    DOWN_PEAK_MAX      = 0.60f;  // its peak is under 60 % of your normal peak ...
static const float    DOWN_FALL_MIN      = 0.40f;  // ... it falls at least 40 % as far as yours ...
static const float    DOWN_BACK          = 0.75f;  // ... and comes back up by 75 % of that ...
static const uint32_t DOWN_BACK_MS       = 250;    // ... within this time
static const float    DOWN_GAIN          = 1.45f;  // size = its fall x this (in units of your normal fall)
static const float    BLINK_FACTORY      = 250.0f; // size used before any calibration
static const uint32_t BLINK_RISE_MS      = 206;    // window before the peak (x your blink speed)
static const uint32_t BLINK_FALL_MS      = 285;    // window after the peak (x your blink speed)
static const uint32_t BLINK_T60_MS       = 54;     // normal blink: 60 % of the fall is done after this
static const float    BLINK_BIGGEST      = 2.5f;   // more than 2.5 x your blink = a pulled forehead cable
static const float    BLINK_SLOWEST      = 3.00f;   // fall slower than this x yours = a glance, not a blink
static const uint32_t BLINK_COMMIT_MS    = 185;    // a jaw movement that starts right after the peak cancels it
static const uint32_t DOUBLE_BLINK_MS    = 800;    // 2nd blink within this time (x your blink speed)
static const uint32_t AFTER_LEFT_MS      = 750;    // blinks right after a double blink belong to it
static const uint32_t BITE_REBOUND_MS    = 490;    // eye signal is not trusted this long after a bite
static const uint32_t BITE_BEFORE_MS     = 120;
// ---- clench ----
static const float    JAW_FACTORY_ON     = 70.0f;
static const uint8_t  JAW_ON_N           = 6;      // 23 ms above the level = bite starts
static const uint8_t  JAW_HOT_N          = 4;      // 16 ms above the level already spoils a blink measured at that moment
static const uint8_t  JAW_DEEP_N         = 5;      // bite over: 20 ms fully relaxed (near the resting noise) ...
static const float    JAW_DEEP_PEAK      = 0.10f;  // ... = resting noise + 10 % of this bite's strength
static const uint8_t  JAW_OFF_N          = 22;     // ... or 86 ms clearly weaker
static const float    JAW_OFF_PEAK       = 0.36f;  // ... = under 36 % of this bite's own strength
static const float    JAW_OFF_ON         = 0.65f;  // ... or under 65 % of the start level
static const float    JAW_PEAK_MIN       = 0.80f;  // a real bite reaches this part of your calibration bites (talking and yawning are weaker)
static const uint8_t  CLIP_RUN           = 4;      // 4 samples in a row (16 ms) at the end of the range = a cable, not a muscle
static const uint32_t JAW_CLIP_MS        = 250;    // a pulled or bumped cable hits the end of the range: no bites until this long after it
static const uint32_t JAW_MIN_MS         = 75;     // shorter = a twitch
static const uint32_t DOUBLE_BITE_MS     = 760;    // 2nd bite starts within this time after the 1st one ended
static const uint32_t TRIPLE_BITE_MS     = 480;    // no 3rd bite for this long -> TURN RIGHT goes out
// talking, chewing and yawning keep the jaw a little busy all the time; a command bite comes suddenly, from a quiet jaw
static const float    BUSY_LEVEL         = 0.55f;  // 'busy' = above 55 % of the bite level
// steady tension (teeth lightly pressed together, or a pad that got noisier) is not talking: the levels are lifted with it
static const float    TONE_GAIN          = 1.70f;  // the lowest value of the last second x this = a bit above its average
static const float    TONE_MAX           = 0.42f;  // but never more than this part of your bite, so a bite always gets through
static const float    TONE_BEFORE        = 0.62f;  // with a tense jaw: a command is clearly stronger than everything in the 0.65 s before it
static const float    TONE_AFTER         = 1.10f;  // and after it the jaw is not busier than before (average now / strongest value before)
static const uint32_t BUSY_BEFORE_MS     = 650;    // the jaw must be quiet this long before a command
static const uint32_t BUSY_RAMP_MS       = 170;    // a bite gets strong within this time (a yawn grows slowly)
static const uint32_t TALK_QUIET_MS      = 1000;   // after talking / chewing the jaw must rest this long
static const uint32_t BITE_LONG_MS       = 1700;   // longer = not a command
static const uint32_t STUCK_MS           = 4500;   // jaw signal high this long = an electrode problem, not a bite
static const uint32_t QUEUE_MAX_MS       = 1500;   // a command waiting for the previous move is dropped after this
static const uint32_t COOLDOWN_MS        = 420;    // pause between two moves
static const float    LEFT_GLANCE        = 1.8f;   // the same check for a double blink, with more room (it is decided sooner)
static const float    GLANCE_FRAC        = 0.32f;  // eye level still shifted by more than this part of a blink = looking down / up

// =============================================================================
// 5. TYPES
// =============================================================================
enum BiquadKind : uint8_t { BQ_LOWPASS, BQ_HIGHPASS, BQ_NOTCH };
enum SysMode : uint8_t { MODE_BOOT, MODE_OFFSET, MODE_WARMUP, MODE_RUN };
enum Move : uint8_t { MV_NONE, MV_FORWARD, MV_REVERSE, MV_LEFT, MV_RIGHT };
enum LockState : uint8_t { LOCK_LOCKED, LOCK_RELEASE, LOCK_ACTIVE };
enum JawSource : uint8_t { SRC_TEMPLES = 0, SRC_FOREHEAD = 1, SRC_BOTH = 2 };
enum Light : uint8_t { L_OFF, L_WAIT, L_BLINK, L_CLENCH, L_CLOSE, L_LOCKED, L_HOLD, L_ACTIVE, L_MOVE };
enum CalPhase : uint8_t { CAL_OFF, CAL_REST, CAL_BLINK, CAL_CLENCH, CAL_SQUEEZE };

struct Biquad {                                   // direct form II transposed, RBJ design
  float b0, b1, b2, a1, a2, z1, z2;
  void design(BiquadKind k, double fs, double f0, double q) {
    const double w = 2.0 * DSP_PI * f0 / fs, c = cos(w), al = sin(w) / (2.0 * q), a0 = 1.0 + al;
    double n0 = 1.0, n1 = -2.0 * c, n2 = 1.0;
    if (k == BQ_LOWPASS) { n0 = (1.0 - c) * 0.5; n1 = 1.0 - c; n2 = n0; }
    if (k == BQ_HIGHPASS) { n0 = (1.0 + c) * 0.5; n1 = -(1.0 + c); n2 = n0; }
    b0 = (float)(n0 / a0); b1 = (float)(n1 / a0); b2 = (float)(n2 / a0);
    a1 = (float)(-2.0 * c / a0); a2 = (float)((1.0 - al) / a0);
    reset();
  }
  void reset() { z1 = z2 = 0.0f; }
  inline float process(float x) {
    const float y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }
};

struct Median5 {
  float b[5];
  uint8_t i;
  void reset() { for (uint8_t k = 0; k < 5; ++k) b[k] = 0.0f; i = 0; }
  inline float process(float x) {
    b[i] = x;
    i = (uint8_t)((i + 1) % 5);
    float s[5];
    for (uint8_t k = 0; k < 5; ++k) s[k] = b[k];
    for (uint8_t k = 1; k < 5; ++k) {
      const float key = s[k];
      int8_t j = (int8_t)(k - 1);
      while (j >= 0 && s[j] > key) { s[j + 1] = s[j]; --j; }
      s[j + 1] = key;
    }
    return s[2];
  }
};

template <uint8_t N> struct MovingAvg {            // N = power of two; re-summed every round (no float drift)
  float b[N];
  float sum;
  uint8_t i;
  void reset() { for (uint8_t k = 0; k < N; ++k) b[k] = 0.0f; sum = 0.0f; i = 0; }
  inline float process(float x) {
    sum += x - b[i];
    b[i] = x;
    i = (uint8_t)((i + 1) & (N - 1));
    if (i == 0) { float s = 0.0f; for (uint8_t k = 0; k < N; ++k) s += b[k]; sum = s; }
    return sum / (float)N;
  }
};

struct Channel {
  float offset;
  Biquad notch, bp[4], emgNotch, emgHp[2], levelLp;
  Median5 med, rawMed;
  MovingAvg<32> slow;
  MovingAvg<16> fast;
  float eye;       // 0.35 - 12 Hz: blinks and eye movements
  float emg;       // muscle strength, 125 ms average (lock, squeeze)
  float jaw;       // muscle strength, 62 ms average (quick bites)
  float level;     // slow level (< 2 Hz): where the eyes point
  float swing;     // usual size of the fast swings (mains hum + muscle), 2 s average
  float side;      // +1, or -1 = the two electrodes are on the other way round (eye and level are turned around)
  uint16_t swingN;
  void design() {
    const double fs = (double)FS_HZ;
    notch.design(BQ_NOTCH, fs, 50.0, 4.5);
    bp[0].design(BQ_HIGHPASS, fs, EYE_HP_HZ, 0.54119610);
    bp[1].design(BQ_HIGHPASS, fs, EYE_HP_HZ, 1.30656296);
    bp[2].design(BQ_LOWPASS, fs, 12.0, 0.54119610);
    bp[3].design(BQ_LOWPASS, fs, 12.0, 1.30656296);
    emgNotch.design(BQ_NOTCH, fs, 50.0, 4.5);
    emgHp[0].design(BQ_HIGHPASS, fs, 15.0, 0.54119610);
    emgHp[1].design(BQ_HIGHPASS, fs, 15.0, 1.30656296);
    levelLp.design(BQ_LOWPASS, fs, 2.0, 0.70710678);
    side = 1.0f;
    reset();
  }
  void reset() {
    notch.reset(); emgNotch.reset(); emgHp[0].reset(); emgHp[1].reset(); levelLp.reset();
    for (uint8_t k = 0; k < 4; ++k) bp[k].reset();
    med.reset(); rawMed.reset(); slow.reset(); fast.reset();
    eye = emg = jaw = level = swing = 0.0f;
    swingN = 0;
  }
  inline void process(float raw) {
    const float x = raw - offset;
    const float d = med.process(notch.process(x));
    float e = d;
    for (uint8_t k = 0; k < 4; ++k) e = bp[k].process(e);
    eye = side * e;
    const float m = rawMed.process(x), jump = fabsf(x - m);          // single-sample electrode pops are not muscle
    if (swingN < 512) ++swingN;
    swing += (jump - swing) / (float)swingN;
    const float r = fabsf(emgHp[1].process(emgHp[0].process(emgNotch.process(jump > fmaxf(EMG_POP_REJECT, EMG_POP_HUM * swing) ? m : x))));
    emg = slow.process(r);
    jaw = fast.process(r);
    level = side * levelLp.process(d);
  }
};

struct QTrack {                                    // running percentile = resting noise
  float q, p;
  uint32_t n;
  void add(float x) {
    if (n == 0) { q = x; n = 1; return; }
    const float s = ((n < 2560) ? 0.003f : 0.0002f) * (fabsf(q) + 20.0f);
    q += (x > q) ? s * p : -s * (1.0f - p);
    if (q < 0.0f) q = 0.0f;
    ++n;
  }
};

struct Tone {                                      // steady muscle tension = the lowest value of the last second (8 x 125 ms)
  float bin[8], low;
  uint8_t cnt, pos;
  bool add(float x) {                              // true = 1/8 s is over, level() is new
    low = (cnt == 0) ? x : fminf(low, x);
    if (++cnt < 32) return false;
    cnt = 0;
    bin[pos] = low;
    pos = (uint8_t)((pos + 1) & 7);
    return true;
  }
  float level() const { float m = bin[0]; for (uint8_t i = 1; i < 8; ++i) m = fminf(m, bin[i]); return m; }
};

struct Blink { float rise, fall, peak, size, base; uint32_t peakMs; float t60; };

struct Profile {                                   // everything calibration learns about you (saved in flash)
  uint32_t magic;
  float blinkSize, blinkFall, blinkPeak, blinkSpeed;   // blink size, its opening half, its height, speed factor (1 = normal, 2 = twice as slow)
  float jawOn, jawTypical;                         // bite starts above jawOn
  uint8_t jawSrc, flipV;                           // flipV = 1: the forehead electrodes are on the other way round
  uint16_t biteMs;
  float unlockLevel, unlockRatio, unlockHMax, unlockAvg;    // eye-squeeze unlock
  float closeNeed;
  uint8_t closeOff, unlockBite, reserved2[2];
  float biteLevel, biteAvg;                        // bite-and-hold unlock (only if the squeeze is too weak to see)
  uint32_t check;                                  // checksum of everything before it
};
static_assert(sizeof(Profile) == 68, "no hidden padding: the saved bytes are exactly the fields");
static const uint32_t PROFILE_MAGIC = 0x4E583135UL;  // "NX15"

// =============================================================================
// 6. STATE
// =============================================================================
static Channel chH, chV;
static Preferences prefs;
static Profile me;
static bool calibrated = false, profileSaved = false;
static float blinkGain = 1.0f, jawGain = 1.0f;     // keys + - j J
static uint32_t turnMs = TURN_PULSE_MS;

static SysMode sysMode = MODE_BOOT;
static uint16_t modeCount = 0;
static double sumH = 0, sumV = 0, sum2H = 0, sum2V = 0;
static uint32_t sampleIndex = 0;
static CalPhase calPhase = CAL_OFF;
static bool onRail = false, satV = false, satH = false;
static uint16_t satRunV = 0, clrRunV = 0, satRunH = 0, clrRunH = 0;
static uint32_t deafUntilMs = 0;                   // an electrode just came back: no gestures
static uint32_t eyeDeafUntilMs = 0;                // the forehead signal hit the end of its range: no blinks for a moment
static uint32_t clipVMs = 0, clipHMs = 0;          // last time a signal was stuck at the end of its range

static QTrack nzEye = {0, 0.75f, 0}, nzLvl = {0, 0.90f, 0}, nzV = {0, 0.5f, 0}, nzH = {0, 0.5f, 0};

// eye stream
static const uint16_t RING = 256;                  // 1 s
static float vRing[RING];
static float jRingV[RING], jRingH[RING];
static bool zUp = true, zOpen = false;
static float zHi = 0, zLo = 0, zPk = 0, zRise = 0, zBase = 0;
static uint32_t zHiN = 0, zPkN = 0;                // sample numbers
static uint32_t eyeStartN = 0;                     // samples before this one are not part of a blink
static bool candHave = false;
static Blink cand;
static bool downHave = false;                      // a possible 'downward' blink: does it come back up?
static Blink down;
static float downLo = 0;
static uint32_t downN = 0, backUntilN = 0;
static float levelBase = 0.0f;
static uint16_t calmRun = 0;

// jaw stream
static bool biteIn = false, biteTense = false;
static uint8_t biteOnCnt = 0, biteOffCnt = 0, biteDeepCnt = 0;
static float bitePeak = 0;
static uint32_t biteOnMs = 0, biteOffMs = 0, jawHotMs = 0, jawHintMs = 0;
static bool biteEver = false, jawHotEver = false;
static bool busyIn = false, busyHadBite = false;   // weak jaw activity (talking, chewing, yawning)
static uint8_t busyOnCnt = 0, busyOffCnt = 0;
static uint32_t busyOnMs = 0, busyEndMs = 0, busyGapMs = 60000;
static Tone jawSteady, foreSteady;                 // all zero at the start
static float jawTone = 0, foreTone = 0;            // steady tension of the jaw (teeth pressed together) and of the forehead (a frown)
static float biteLvl = 0, biteFloor = 0;           // the levels when this bite started: they do not move while it lasts
static float biteBefore = 0;                       // strongest jaw value just before this bite
static float bite1Before = 0, bite1Peak = 0;       // the same for the 1st bite of a command, and its strength

// commands
static uint8_t pendKind = 0;                       // 0 nothing, 1 blink, 2 bite
static uint8_t pendBites = 0;
static Blink pendBlink, softBlink;
static bool softHave = false;
static uint32_t blinkMuteUntilMs = 0;
static bool talking = false;
static uint32_t talkLastMs = 0;
static Move queued = MV_NONE;
static uint32_t queuedMs = 0;
static bool moving = false, cooling = false;
static uint32_t moveMs = 0, moveLen = 0;
static uint32_t cntF = 0, cntR = 0, cntL = 0, cntT = 0, cntSoft = 0, cntTalk = 0;

// lock
static LockState lockState = LOCK_LOCKED;
static bool holdOn = false, holdTicked = false, holdBite = false, closeSeen = false, closeHinted = false;
static uint32_t holdMs = 0, releaseMs = 0, graceMs = 0, activeMs = 0, lastCmdMs = 0, eyeMoveMs = 0;
static uint32_t hintMs = 0, partMs = 0, reminderMs = 0;
static uint16_t holdGap = 0, relCount = 0;
static uint8_t holdSec = 0;
static float holdSum = 0, holdAvg = 0;             // holdAvg = how strong the squeeze was that unlocked
static uint32_t holdN = 0;
static float lockV = 0, lockH = 0;
static bool readyShown = false;

// radio
static bool radioReady = false;
static char radioCmd = 'S';
static uint8_t radioBurst = 0, radioSeq = 0;
static uint32_t radioChangeMs = 0, radioLastMs = 0, radioSent = 0, radioFail = 0;
static uint8_t myMac[6] = {0, 0, 0, 0, 0, 0};
static volatile uint32_t carMs = 0;                // last answer from the car (written by the radio task)
static volatile uint8_t carLoss = 0;
static volatile bool carEver = false;

// timing / serial
static uint32_t nextTickUs = 0, tickFrac = 0, overruns = 0, statusMs = 0;
static uint8_t txq[4096];
static size_t txHead = 0, txTail = 0, txCount = 0;
static bool plotter = false, recording = false;
static uint32_t txLost = 0;

static uint32_t clockMs = 0;                       // read once per loop(): every part of one tick sees the same time
static uint32_t nowMs() { return clockMs; }
static bool before(uint32_t t) { return (int32_t)(t - nowMs()) > 0; }        // t is still in the future
static uint32_t since(uint32_t t) { return (uint32_t)(nowMs() - t); }
static void longer(uint32_t &t, uint32_t ms) { if ((int32_t)(t - nowMs() - ms) < 0) t = nowMs() + ms; }   // t = at least ms from now
static void deafFor(uint32_t ms) { longer(deafUntilMs, ms); }
static void refresh(uint32_t &t) { if (!before(t)) t = nowMs(); }    // an old time stays 'over' even after 24 days without a restart

// =============================================================================
// 7. SERIAL (never blocks the sampler: text waits in RAM until the port takes it)
// =============================================================================
static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...) {
  char line[256];
  va_list a;
  va_start(a, fmt);
  int n = vsnprintf(line, sizeof(line), fmt, a);
  va_end(a);
  if (n <= 0) return;
  if (n >= (int)sizeof(line)) { n = (int)sizeof(line) - 1; line[n - 1] = '\n'; }
  if (txCount + (size_t)n > sizeof(txq)) { ++txLost; return; }
  for (int i = 0; i < n; ++i) { txq[txHead] = (uint8_t)line[i]; txHead = (txHead + 1) % sizeof(txq); }
  txCount += (size_t)n;
}
static void txService() {
  while (txCount > 0) {
    int room = Serial.availableForWrite();
    if (room <= 0) return;
    size_t n = txCount;
    if (n > (size_t)room) n = (size_t)room;
    if (n > sizeof(txq) - txTail) n = sizeof(txq) - txTail;
    if (n > 128) n = 128;
    const size_t w = Serial.write(&txq[txTail], n);
    if (w == 0) return;
    txTail = (txTail + w) % sizeof(txq);
    txCount -= w;
    if (w >= 128) return;                          // the rest goes out in the next loop
  }
}

// =============================================================================
// 8. LIGHT + BUZZER
// =============================================================================
static Light lightNow = L_OFF, lightCue = L_OFF;
static uint32_t lightCueUntilMs = 0;
static void lightWrite(uint8_t r, uint8_t g, uint8_t b) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR * 10000 + ESP_ARDUINO_VERSION_MINOR * 100 + ESP_ARDUINO_VERSION_PATCH >= 30007)
  rgbLedWrite(PIN_RGB, r, g, b);
#else
  neopixelWrite(PIN_RGB, r, g, b);
#endif
}
static void lightSet(Light l) {
  if (l == lightNow) return;
  lightNow = l;
  const uint8_t k = RGB_LEVEL, h = (uint8_t)(RGB_LEVEL / 2), w = (uint8_t)(RGB_LEVEL / 6 + 1);
  switch (l) {
    case L_WAIT:   lightWrite(w, w, w); break;
    case L_BLINK:  lightWrite(0, 0, (uint8_t)(k > 127 ? 255 : k * 2)); break;       // blue
    case L_CLENCH: lightWrite(k, 0, k); break;                      // purple
    case L_CLOSE:  lightWrite(0, k, k); break;                      // cyan
    case L_LOCKED: lightWrite(h, 0, 0); break;                      // red
    case L_HOLD:   lightWrite(k, h, 0); break;                      // orange
    case L_ACTIVE: lightWrite(0, h, 0); break;                      // green
    case L_MOVE:   lightWrite(k, k, k); break;                      // white
    default:       lightWrite(0, 0, 0); break;
  }
}
static void cue(Light l, uint32_t ms) { lightCue = l; lightCueUntilMs = nowMs() + ms; }

static const uint32_t BUZZ_HZ = 2048;                               // 8 x 256 Hz: its ripple is invisible to the filters
static const uint16_t *bzSeq = nullptr;
static uint8_t bzLen = 0, bzIdx = 0;
static uint32_t bzMs = 0, bzQuietMs = 0;
static bool bzOn = false, bzReady = true;
static const uint16_t BZ_GO[] = {120}, BZ_OK[] = {30}, BZ_TICK[] = {50}, BZ_LOCK[] = {450}, BZ_NO[] = {160, 110, 160},
                      BZ_OPEN[] = {80, 60, 80, 60, 260}, BZ_RELAX[] = {60, 80, 60};
static void buzzOut(bool on) {
  if (!bzReady) return;
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  ledcWrite(PIN_BUZZER, on ? 128 : 0);
#else
  ledcWrite(2, on ? 128 : 0);
#endif
  bzOn = on;
  if (!on) bzQuietMs = nowMs() + 100;
}
static void buzzInit() {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  bzReady = ledcAttach(PIN_BUZZER, BUZZ_HZ, 8);
#else
  ledcSetup(2, BUZZ_HZ, 8);
  ledcAttachPin(PIN_BUZZER, 2);
#endif
  buzzOut(false);
}
static void buzzPlay(const uint16_t *s, uint8_t n) { bzSeq = s; bzLen = n; bzIdx = 0; bzMs = nowMs(); buzzOut(true); }
#define buzz(s) buzzPlay(s, (uint8_t)(sizeof(s) / sizeof(s[0])))
static void buzzService() {
  if (!bzSeq || since(bzMs) < bzSeq[bzIdx]) return;
  bzMs = nowMs();
  if (++bzIdx >= bzLen) { bzSeq = nullptr; buzzOut(false); return; }
  buzzOut((bzIdx & 1u) == 0);
}
static bool buzzing() { return bzOn || before(bzQuietMs); }

// =============================================================================
// 9. RADIO
// =============================================================================
static void onCarAnswer(const uint8_t *data, int len) {
  if (len != (int)sizeof(CarAnswer) || data[0] != 'N' || data[1] != 'K' || data[4] != myMac[4] || data[5] != myMac[5]) return;
  carLoss = data[2];
  carMs = (uint32_t)millis();
  carEver = true;
}
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
static void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) { (void)info; onCarAnswer(data, len); }
#else
static void onRecv(const uint8_t *mac, const uint8_t *data, int len) { (void)mac; onCarAnswer(data, len); }
#endif
static bool carConnected() {
  const bool ever = carEver;
  const uint32_t last = carMs;                      // BEFORE millis(): the radio task (other core) may write a newer one any moment
  return ever && (uint32_t)((uint32_t)millis() - last) < CAR_SILENT_MS;
}
static void radioInit() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_ps(WIFI_PS_NONE);
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_max_tx_power(RADIO_TX_QDBM);
  if (esp_now_init() != ESP_OK) { say("[RADIO] ERROR: ESP-NOW did not start - press the RST button\n"); return; }
  esp_now_peer_info_t peer;
  memset(&peer, 0, sizeof(peer));
  memcpy(peer.peer_addr, BROADCAST_MAC, 6);
  peer.channel = ESPNOW_CHANNEL;
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;
  if (esp_now_add_peer(&peer) != ESP_OK) { say("[RADIO] ERROR: no broadcast peer - press the RST button\n"); return; }
  esp_wifi_get_mac(WIFI_IF_STA, myMac);
  esp_now_register_recv_cb(onRecv);
  radioReady = true;
  say("[RADIO] ESP-NOW ready on channel %u, this board is %s\n", (unsigned)ESPNOW_CHANNEL, WiFi.macAddress().c_str());
}
static void radioSend(char cmd) { radioCmd = cmd; radioBurst = (uint8_t)(1 + RADIO_REPEATS); radioChangeMs = nowMs(); }
// Called right after a sample was read, so a radio burst never overlaps an ADC reading.
static void radioService() {
  if (!radioReady) return;
  const uint32_t period = (since(radioChangeMs) < FAST_BEAT_SPAN) ? FAST_BEAT_MS : HEARTBEAT_MS;
  if (radioBurst == 0 && since(radioLastMs) < period) return;
  CarPacket p = {'N', 'X', (uint8_t)radioCmd, radioSeq, 'C', (uint8_t)(0x5A ^ (uint8_t)radioCmd ^ radioSeq ^ 'C')};
  if (esp_now_send(BROADCAST_MAC, (const uint8_t *)&p, sizeof(p)) != ESP_OK) { ++radioFail; return; }   // retried on the next tick
  ++radioSeq;
  ++radioSent;
  if (radioBurst > 0) --radioBurst;
  radioLastMs = nowMs();
}

// =============================================================================
// 10. MOVES
// =============================================================================
static const char *moveName(Move m) {
  static const char *const n[] = {"none", "FORWARD", "REVERSE", "TURN LEFT", "TURN RIGHT"};
  return n[m];
}
static bool moveStart(Move m) {
  if (m == MV_NONE || moving || cooling) return false;
  static const char c[] = {'S', 'F', 'R', '<', '>'};
  moveLen = (m == MV_LEFT || m == MV_RIGHT) ? turnMs : DRIVE_PULSE_MS;
  moving = true;
  moveMs = nowMs();
  radioSend(c[m]);
  if (m == MV_FORWARD) ++cntF; else if (m == MV_REVERSE) ++cntR; else if (m == MV_LEFT) ++cntL; else ++cntT;
  return true;
}
static void clearPending() {
  pendKind = 0;
  pendBites = 0;
  candHave = false;
  softHave = false;
  queued = MV_NONE;
}
static void stopAll() { radioSend('S'); moving = cooling = false; clearPending(); }
static void fire(Move m) {                          // a gesture was recognised
  if (lockState != LOCK_ACTIVE || before(graceMs)) return;
  lastCmdMs = nowMs();
  if (moveStart(m)) { say("[CMD  %8.2fs] >>> %s\n", (double)nowMs() / 1000.0, moveName(m)); return; }
  queued = m;                                      // previous move still running: send it right after
  queuedMs = nowMs();
}
static void moveService() {
  if (moving && since(moveMs) >= moveLen) { moving = false; cooling = true; moveMs = nowMs(); radioSend('S'); lastCmdMs = nowMs(); }
  else if (cooling && since(moveMs) >= COOLDOWN_MS) cooling = false;
  if (queued != MV_NONE && !moving && !cooling) {
    const Move m = queued;
    queued = MV_NONE;
    if (since(queuedMs) < QUEUE_MAX_MS) fire(m);
  }
}

// =============================================================================
// 11. LEVELS (your calibration, never inside the resting noise)
// =============================================================================
static float eyeNoise() { return nzEye.n >= 512 ? nzEye.q : 0.0f; }
static float glitchV = 0, glitchH = 0;              // temporary extra floor after a stuck muscle signal; fades within seconds
static float jawNoise() {
  const float v = fmaxf(nzV.n >= 512 ? nzV.q : 0.0f, glitchV), h = fmaxf(nzH.n >= 512 ? nzH.q : 0.0f, glitchH);
  return me.jawSrc == SRC_TEMPLES ? h : me.jawSrc == SRC_FOREHEAD ? v : fmaxf(v, h);
}
static float jawNow() {                            // (with the temple pad off, driving is paused: see padFault)
  if (me.jawSrc == SRC_FOREHEAD) return chV.jaw;
  if (me.jawSrc == SRC_TEMPLES) return chH.jaw;
  return fmaxf(chV.jaw, chH.jaw);
}
// resting level right now: the learned noise, or steady tension since then
static bool jawTense() { return TONE_GAIN * jawTone > 1.4f * jawNoise() + 5.0f; }
static float jawFloor() { return fmaxf(jawNoise(), fminf(TONE_GAIN * jawTone, TONE_MAX * me.jawTypical * jawGain)); }
static float jawOnLevel() { return fmaxf(me.jawOn * jawGain, 2.2f * jawFloor() + 8.0f); }
// An electrode this calibration needs is off: never guess with the other one, stop instead.
static bool padFault() {
  if (satV) return true;
  if (!satH) return false;
  if (calPhase != CAL_OFF || me.jawSrc != SRC_FOREHEAD) return true;
  // clench read from the forehead: the temples are still needed to tell closed eyes from a held bite
  return SAFETY_LOCK && lockState != LOCK_ACTIVE && (me.unlockBite || me.unlockRatio > 0.0f || me.unlockHMax > 0.0f);
}
// Your everyday blinks are measured all the time (while LOCKED every blink is one). The limit
// for a command then sits between them and your firm calibration blinks.
static float dailyRing[12];
static uint8_t dailyN = 0, dailyPos = 0;
static float dailyBlink = 0.0f;                    // median everyday blink, 0 = not known yet
static float calDaily[12];                         // everyday blinks seen while you calibrated the clenches
static uint8_t calDailyN = 0;
static void dailyAdd(float size) {
  if (size > 0.88f * me.blinkSize || size < 0.30f * me.blinkSize) return;
  dailyRing[dailyPos] = size;
  dailyPos = (uint8_t)((dailyPos + 1) % 12);
  if (dailyN < 12) ++dailyN;
  if (dailyN < 3) return;
  float s[12];
  for (uint8_t i = 0; i < dailyN; ++i) s[i] = dailyRing[i];
  std::sort(s, s + dailyN);
  dailyBlink = s[dailyN / 2];
}
static float blinkNeed(bool second) {
  const float med = me.blinkSize * blinkGain, nz = eyeNoise();
  float frac = second ? BLINK_FIRM_2ND : BLINK_FIRM;
  if (dailyBlink > 0.0f) {
    const float r = fminf(dailyBlink / me.blinkSize, 0.80f);
    frac = fminf(fmaxf(r + BLINK_SPLIT * (1.0f - r), 0.60f), 0.86f) + (second ? BLINK_FIRM_2ND - BLINK_FIRM : 0.0f);
  }
  float n = fminf(frac * med, med - BLINK_NOISE_K * nz);
  n = fmaxf(n, 0.5f * med);
  return fmaxf(n, fminf(2.6f * nz, 0.9f * med));
}
static float unlockNeed() {
  float l = fmaxf(me.unlockLevel, 2.2f * nzV.q + 6.0f), t = TONE_GAIN * foreTone;     // t: clearly more than a frown that is already there
  if (me.unlockAvg > 0.0f) {                       // always reachable: at most 60 % (on top of a frown 80 %) of your squeeze
    l = fminf(l, 0.60f * me.unlockAvg / 0.35f);
    t = fminf(t, 0.80f * me.unlockAvg / 0.35f);
  }
  return fmaxf(l, t);
}
static float biteHoldNeed() {
  float l = fmaxf(me.biteLevel > 0.0f ? me.biteLevel : me.jawOn, 2.2f * nzH.q + 8.0f);
  if (me.biteAvg > 0.0f) l = fminf(l, 0.60f * me.biteAvg / 0.40f);
  return l;
}
static uint32_t scaled(uint32_t ms) { return (uint32_t)((float)ms * me.blinkSpeed); }
static void factoryProfile() {
  memset(&me, 0, sizeof(me));
  me.magic = PROFILE_MAGIC;
  me.blinkSize = BLINK_FACTORY; me.blinkFall = 1.35f * BLINK_FACTORY; me.blinkPeak = 0.8f * BLINK_FACTORY; me.blinkSpeed = 1.0f;
  me.jawOn = JAW_FACTORY_ON; me.jawTypical = 180.0f; me.jawSrc = SRC_BOTH; me.biteMs = 300;
  me.unlockLevel = 30.0f;
}

// =============================================================================
// 12. COMMAND LOGIC: how many blinks, how many bites?
// =============================================================================
static void nowTalking();
static bool listening() { return lockState == LOCK_ACTIVE && !before(graceMs); }

// average jaw value of the last 0.3 s
static float jawMean() {
  float sH = 0.0f, sV = 0.0f;
  for (uint32_t k = 1; k <= 77; ++k) { sH += jRingH[(sampleIndex - k) % RING]; sV += jRingV[(sampleIndex - k) % RING]; }
  return (me.jawSrc == SRC_TEMPLES ? sH : me.jawSrc == SRC_FOREHEAD ? sV : fmaxf(sH, sV)) / 77.0f;
}
static void decideBites() {
  // After a real bite the jaw is as quiet as before it. Still busy = the start of a yawn, of chewing or talking.
  const float quiet = fmaxf(BUSY_LEVEL * fmaxf(me.jawOn * jawGain, 2.2f * jawNoise() + 8.0f), 1.8f * jawNoise() + 5.0f);
  if (jawMean() > fmaxf(quiet, TONE_AFTER * bite1Before)) { nowTalking(); return; }
  const uint8_t n = pendBites;
  pendKind = 0;
  pendBites = 0;
  if (n == 1) fire(MV_FORWARD);
  else if (n == 2) fire(MV_RIGHT);
}
// is the eye level back where it was before the blink? If not: looking down / up
static bool glance(float room) {
  const float shift = chV.level - pendBlink.base;
  if (fabsf(shift) <= room * fmaxf(GLANCE_FRAC * me.blinkSize, 2.2f * (nzLvl.n >= 512 ? nzLvl.q : 0.0f))) return false;
  say("[EYE] ignored: eyes moved (level %+.0f), not a blink\n", (double)shift);
  return true;
}
static void decideBlink() {
  pendKind = 0;
  if (!glance(1.0f)) fire(MV_REVERSE);
}
static void onBlink(const Blink &b) {               // a complete blink, no jaw muscle near it
  if (calPhase != CAL_OFF) {
    if (calPhase == CAL_CLENCH && calDailyN < 12) calDaily[calDailyN++] = b.size;
    return;
  }
  if (lockState == LOCK_LOCKED && !holdOn) dailyAdd(b.size);
  if (!listening() || (int32_t)(blinkMuteUntilMs - b.peakMs) > 0) return;
  const bool high = b.peak >= QUICK_PEAK_MIN * me.blinkPeak * blinkGain || b.fall >= SECOND_FALL_MIN * me.blinkFall * blinkGain;   // not just the eye signal swinging back
  const bool second = pendKind == 1 && (uint32_t)(b.peakMs - pendBlink.peakMs) <= scaled(DOUBLE_BLINK_MS);
  // quick pair: people never blink twice within 0.3 s by accident, so softer blinks count here
  const float quickNeed = QUICK_PAIR_MIN * me.blinkSize * blinkGain;
  const bool quick2 = second && (uint32_t)(b.peakMs - pendBlink.peakMs) <= scaled(QUICK_PAIR_MS) && b.size >= quickNeed && high;
  const bool quick1 = !second && softHave && (uint32_t)(b.peakMs - softBlink.peakMs) <= scaled(QUICK_PAIR_MS) && b.size >= quickNeed && high &&
                      softBlink.size >= QUICK_UNEVEN * b.size && fmaxf(b.size, softBlink.size) >= blinkNeed(true);
  softHave = false;
  if (quick1 || quick2) {
    if (quick1 && pendKind == 2) decideBites();
    say("[EYE  %8.2fs] quick double blink %.0f + %.0f\n", (double)nowMs() / 1000.0, (double)(quick1 ? softBlink.size : pendBlink.size), (double)b.size);
    lastCmdMs = nowMs();
    if (quick1 && pendKind == 1) decideBlink();
    if (quick1) pendBlink = softBlink;
    pendKind = 0;
    blinkMuteUntilMs = b.peakMs + scaled(AFTER_LEFT_MS);
    if (!glance(LEFT_GLANCE)) fire(MV_LEFT);
    return;
  }
  const float need = blinkNeed(second);
  if (b.size < need || (second && !high)) {
    softBlink = b;
    softHave = b.size >= quickNeed;
    ++cntSoft;
    if (blinkGain <= 1.0f || b.size < need / blinkGain) dailyAdd(b.size);     // with '+' pressed, a firm blink that is only just too soft is not an everyday one
    say("[EYE  %8.2fs] soft blink %.0f (a command is %.0f+) - ignored\n", (double)nowMs() / 1000.0, (double)b.size, (double)need);
    return;
  }
  lastCmdMs = nowMs();
  if (pendKind == 2) decideBites();                 // the bite before it is finished
  if (second) {
    if (pendBlink.size < BLINK_UNEVEN * b.size) {   // the 1st one was an everyday blink
      say("[EYE  %8.2fs] firm blink %.0f after a soft one\n", (double)nowMs() / 1000.0, (double)b.size);
      pendBlink = b;
      return;
    }
    say("[EYE  %8.2fs] double blink %.0f + %.0f\n", (double)nowMs() / 1000.0, (double)pendBlink.size, (double)b.size);
    pendKind = 0;
    blinkMuteUntilMs = b.peakMs + scaled(AFTER_LEFT_MS);
    if (!glance(LEFT_GLANCE)) fire(MV_LEFT);
    return;
  }
  if (pendKind == 1) decideBlink();                 // an older single blink is still waiting
  say("[EYE  %8.2fs] blink %.0f (rise %.0f fall %.0f)\n", (double)nowMs() / 1000.0, (double)b.size, (double)b.rise, (double)b.fall);
  pendKind = 1;
  pendBlink = b;
}
static void onBite(uint32_t len, float peak) {
  if (!listening()) return;
  lastCmdMs = nowMs();
  if (talking) { talkLastMs = nowMs(); return; }
  if (pendKind == 1) decideBlink();
  pendKind = 2;
  ++pendBites;
  say("[JAW  %8.2fs] clench %u: %lu ms, strength %.0f\n", (double)nowMs() / 1000.0, (unsigned)pendBites, (unsigned long)len, (double)peak);
  if (pendBites >= 3) nowTalking();
}
static void commandService() {
  if (talking && !biteIn && !busyIn && since(talkLastMs) >= TALK_QUIET_MS) talking = false;
  // with a tense jaw the level may be touched again: weak for 0.3 s = not the start of another bite
  const bool quiet = (!biteIn && biteOnCnt == 0) || (biteIn && biteTense && since(biteOnMs) > 300 && bitePeak < JAW_PEAK_MIN * me.jawTypical * jawGain);
  if (pendKind == 2 && quiet && since(biteOffMs) >= (pendBites >= 2 ? TRIPLE_BITE_MS : DOUBLE_BITE_MS)) decideBites();
  if (pendKind == 1 && since(pendBlink.peakMs) > scaled(DOUBLE_BLINK_MS)) {
    // a 2nd blink that started in time is still being measured?
    const uint32_t pkAge = (uint32_t)((sampleIndex - zPkN) * 1000UL / FS_HZ);
    const bool busy = candHave || downHave || (zOpen && (uint32_t)(since(pendBlink.peakMs) - pkAge) <= scaled(DOUBLE_BLINK_MS));
    if (!busy || since(pendBlink.peakMs) > scaled(DOUBLE_BLINK_MS) + 600) decideBlink();
  }
}

// =============================================================================
// 13. JAW STREAM: every bite, from start to end
// =============================================================================
static void nowTalking() {
  if (!talking && pendKind == 2) { ++cntTalk; say("[JAW] talking / chewing / yawning - ignored\n"); }
  if (pendKind == 2) { pendKind = 0; pendBites = 0; }
  talking = true;
  talkLastMs = nowMs();
}
// Talking and chewing always have gaps, so their lowest value is low. Steady tension has none.
static void toneSample(float j) {
  if (jawSteady.add(j) && !(biteIn && bitePeak >= JAW_PEAK_MIN * me.jawTypical * jawGain)) jawTone = jawSteady.level();   // (a real bite that is being held is not tension)
}
// strongest jaw value from 650 to 100 ms before now
static float jawBefore() {
  float m = 0.0f;
  for (uint32_t k = 26; k <= 166; ++k) {
    const uint32_t n = (sampleIndex - k) % RING;
    if (me.jawSrc != SRC_FOREHEAD) m = fmaxf(m, jRingH[n]);
    if (me.jawSrc != SRC_TEMPLES) m = fmaxf(m, jRingV[n]);
  }
  return m;
}
static void busySample(float j, float on) {
  const float lvl = fmaxf(BUSY_LEVEL * on, 1.8f * jawFloor() + 5.0f);
  if (!busyIn) {
    busyOnCnt = (j > lvl) ? (uint8_t)(busyOnCnt + 1) : (uint8_t)0;
    if (busyOnCnt < 10) return;
    busyIn = true;
    busyHadBite = false;
    busyOffCnt = 0;
    busyOnMs = nowMs() - 39;
    busyGapMs = busyOnMs - busyEndMs;               // how long the jaw was quiet before
    return;
  }
  if (talking) talkLastMs = nowMs();
  busyOffCnt = (j < 0.8f * lvl) ? (uint8_t)(busyOffCnt + 1) : (uint8_t)0;
  if (busyOffCnt < 12) return;
  busyIn = false;
  busyOnCnt = 0;
  busyEndMs = nowMs() - 47;
  // a weak burst while a bite waits for its partner: speech
  if (pendKind == 2 && !busyHadBite && (int32_t)(busyOnMs - biteOffMs) > 150 && busyEndMs - busyOnMs >= 60) nowTalking();
}
static void glitchFade(float &g, float emg, float normal) {
  if (g <= 0.0f) return;
  if (emg < g) g += (emg - g) / 100.0f;            // follows the signal down in about 0.4 s
  if (g < 1.3f * normal + 3.0f) g = 0.0f;
}
// true while the muscle signal cannot be trusted: a cable bump looks just like a short, strong bite
static bool jawSpoiled() {
  return (me.jawSrc != SRC_FOREHEAD && since(clipHMs) < JAW_CLIP_MS) || (me.jawSrc != SRC_TEMPLES && since(clipVMs) < JAW_CLIP_MS);
}
static void jawSample(float j) {
  glitchFade(glitchH, chH.emg, nzH.q);
  glitchFade(glitchV, chV.emg, nzV.q);
  const float on = jawOnLevel();
  if (jawSpoiled()) {
    if ((biteIn || biteOnCnt >= JAW_HOT_N) && listening()) say("[JAW] ignored: the signal hit its limit (cable moved?)\n");
    biteIn = busyIn = false;
    biteOnCnt = busyOnCnt = 0;
    busyEndMs = nowMs();
    return;
  }
  toneSample(j);
  busySample(j, on);
  if (biteIn || biteOnCnt >= JAW_HOT_N) { jawHotMs = nowMs(); jawHotEver = true; }
  if (!biteIn) {
    if (j > on) {
      if (++biteOnCnt >= JAW_ON_N) {
        biteIn = true;
        biteOnMs = nowMs() - (uint32_t)JAW_ON_N * 1000UL / FS_HZ;
        bitePeak = j;
        biteLvl = on;
        biteFloor = jawFloor();
        biteTense = jawTense();
        biteBefore = jawBefore();
        biteOffCnt = biteDeepCnt = 0;
      }
    } else biteOnCnt = 0;
    return;
  }
  if (j > bitePeak) bitePeak = j;
  if (since(biteOnMs) > STUCK_MS) {                 // nobody bites this long: a loose or glitching electrode
    biteIn = false;
    biteOnCnt = 0;
    const float eh = fmaxf(chH.emg, chH.jaw), ev = fmaxf(chV.emg, chV.jaw);
    bool h = me.jawSrc != SRC_FOREHEAD && eh > 0.6f * on, v = me.jawSrc != SRC_TEMPLES && ev > 0.6f * on;
    if (!h && !v) { h = me.jawSrc != SRC_FOREHEAD; v = !h; }                 // hovering around the level
    if (h) glitchH = 0.6f * eh;                     // only the channel that is stuck, and only for now
    if (v) glitchV = 0.6f * ev;
    if (pendKind == 2) { pendKind = 0; pendBites = 0; }
    if (h) say("[WARN] the temple signal stays high (%.0f, normal %.0f)\n", (double)eh, (double)nzH.q);
    if (v) say("[WARN] the forehead signal stays high (%.0f, normal %.0f)\n", (double)ev, (double)nzV.q);
    say("[WARN] press those electrodes on, or calibrate again (BOOT 1.5 s)\n");
    return;
  }
  if (since(biteOnMs) > BITE_LONG_MS && bitePeak < JAW_PEAK_MIN * me.jawTypical * jawGain) {     // weak and long: tension, not a bite
    biteIn = false;
    biteOnCnt = 0;
    if (pendKind == 2) { pendKind = 0; pendBites = 0; }
    if (listening() && since(jawHintMs) >= 5000) {
      jawHintMs = nowMs();
      say("[JAW] the %s signal stays high (%.0f, normal %.0f): teeth pressed together, or a loose pad? Relax, or bite clearly harder\n",
          jawNow() == chH.jaw ? "temple" : "forehead", (double)j, (double)jawNoise());
    }
    return;
  }
  const float off = fmaxf(JAW_OFF_ON * biteLvl, JAW_OFF_PEAK * bitePeak);
  const float deep = fminf(1.4f * biteFloor + JAW_DEEP_PEAK * bitePeak + 3.0f, off);
  biteDeepCnt = (j < deep) ? (uint8_t)(biteDeepCnt + 1) : (uint8_t)0;
  biteOffCnt = (j < off) ? (uint8_t)(biteOffCnt + 1) : (uint8_t)0;
  if (biteDeepCnt < JAW_DEEP_N && biteOffCnt < JAW_OFF_N) return;
  biteIn = false;
  biteOnCnt = 0;
  biteEver = true;
  biteOffMs = nowMs() - (uint32_t)biteOffCnt * 1000UL / FS_HZ;
  const uint32_t len = biteOffMs - biteOnMs;
  if (len < JAW_MIN_MS) return;
  const float must = JAW_PEAK_MIN * me.jawTypical * jawGain;
  if (bitePeak < must) {                            // too weak: talking, yawning, swallowing
    if (listening() && !talking && busyGapMs >= BUSY_BEFORE_MS && since(jawHintMs) >= 800) {
      jawHintMs = nowMs();
      say("[JAW  %8.2fs] soft clench %.0f (a command is %.0f+) - ignored\n", (double)nowMs() / 1000.0, (double)bitePeak, (double)must);
    }
    return;
  }
  if (len > fmaxf((float)BITE_LONG_MS, 1.6f * (float)me.biteMs + 400.0f)) {
    if (listening()) {
      say("[JAW] very long bite (%lu ms) - ignored\n", (unsigned long)len);
      lastCmdMs = nowMs();
    }
    if (pendKind == 2) { pendKind = 0; pendBites = 0; }
    return;
  }
  busyHadBite = true;
  if (pendBites == 0 || pendKind != 2) {            // 1st bite of a command: sudden, from a quiet (or steadily tense) jaw?
    const bool slow = (int32_t)(biteOnMs - busyOnMs) > (int32_t)BUSY_RAMP_MS, early = busyGapMs < BUSY_BEFORE_MS;
    if (listening() && (slow || early) && !(biteTense && biteBefore < TONE_BEFORE * bitePeak)) {
      if (since(jawHintMs) >= 800) { jawHintMs = nowMs(); say("[JAW  %8.2fs] clench %.0f ignored: your jaw was already busy - relax it for a second first\n", (double)nowMs() / 1000.0, (double)bitePeak); }
      nowTalking();
      return;
    }
    bite1Peak = bitePeak;
    bite1Before = biteBefore;
  } else if (biteTense && bitePeak < 0.5f * bite1Peak) return;           // only the tension going up and down
  onBite(len, bitePeak);
}

// =============================================================================
// 14. EYE STREAM: every blink (lid closes = up, lid opens = down)
// =============================================================================
static float ringAt(uint32_t n) { return vRing[n % RING]; }
static void eyeReset() {
  zUp = true; zOpen = false; candHave = false; downHave = false;
  zHi = zLo = chV.eye; zHiN = eyeStartN = sampleIndex;
  for (uint16_t i = 0; i < RING; ++i) { vRing[i] = chV.eye; }
}
// This sample cannot be trusted: forget the blink that is being measured AND start looking for peaks from here again.
// (Otherwise a peak from before the pause ends right after it and comes out as a ghost blink.)
static void eyeSkip() {
  zUp = true;
  zOpen = candHave = downHave = false;
  zHi = zLo = chV.eye;
  zHiN = eyeStartN = sampleIndex;
  calmRun = 0;
  vRing[sampleIndex % RING] = chV.eye;
  jRingV[sampleIndex % RING] = chV.jaw;
  jRingH[sampleIndex % RING] = chH.jaw;
}
static void calBlink(const Blink &b, uint32_t peakN);
static void sideCheck() {                          // the profile says which way round the forehead electrodes are
  if ((chV.side < 0.0f) == (me.flipV == 1)) return;
  chV.side = -chV.side;
  chV.eye = -chV.eye;
  chV.level = -chV.level;
  levelBase = -levelBase;
  eyeReset();
}

static void blinkCandidate(const Blink &b) {
  if (b.size < 0.4f * me.blinkSize * fminf(blinkGain, 1.0f)) return;         // just the eye wandering
  if (jawHotEver && (int32_t)(jawHotMs + BITE_BEFORE_MS - b.peakMs) > 0) return;                  // a bite moves the eye signal too
  if (biteEver && (uint32_t)(b.peakMs - biteOffMs) < BITE_REBOUND_MS) return;
  cand = b;
  candHave = true;
}
static void blinkMeasured() {                       // peak found, fall complete: is it a blink?
  zOpen = false;
  Blink b;
  b.rise = zRise;
  b.fall = zPk - zLo;
  b.peak = zPk;
  b.size = BLINK_W * b.rise + (1.0f - BLINK_W) * b.fall;
  b.base = zBase;
  b.peakMs = nowMs() - (sampleIndex - zPkN) * 1000UL / FS_HZ;
  uint32_t n = zPkN;
  while (n < sampleIndex && ringAt(n) > zPk - 0.6f * b.fall) ++n;
  b.t60 = (float)(n - zPkN) * 1000.0f / FS_F;
  if (calPhase == CAL_BLINK) { calBlink(b, zPkN); return; }
  if (calPhase == CAL_SQUEEZE) return;
  if (calibrated && b.size > BLINK_BIGGEST * me.blinkSize) {
    if (listening()) say("[EYE] ignored: %.0f is too big for your blink (%.0f) - cable moved?\n", (double)b.size, (double)me.blinkSize);
    return;
  }
  if (b.t60 > BLINK_SLOWEST * (float)BLINK_T60_MS * me.blinkSpeed) return;
  const bool low = b.peak < DOWN_PEAK_MAX * me.blinkPeak;
  if (low && (int32_t)(backUntilN - zPkN) > 0) return;                       // the way back up of a downward blink
  if (low && b.fall >= DOWN_FALL_MIN * me.blinkFall) {
    down = b;
    downLo = zLo;
    downN = sampleIndex;
    downHave = true;
    return;                                         // decided in eyeSample()
  }
  blinkCandidate(b);
}

static void eyeSample(float v) {
  vRing[sampleIndex % RING] = v;
  jRingV[sampleIndex % RING] = chV.jaw;
  jRingH[sampleIndex % RING] = chH.jaw;
  if (!biteIn) levelBase += (chV.level - levelBase) / FS_F;
  const float rev = fmaxf(fmaxf(0.10f * me.blinkSize, 1.2f * eyeNoise()), 10.0f);
  if (zUp) {
    if (v > zHi) { zHi = v; zHiN = sampleIndex; }
    else if (zHi - v > rev) {                       // a peak is over
      zUp = false;
      if (!zOpen) {
        zOpen = true;
        zPk = zHi;
        zPkN = zHiN;
        uint32_t w = scaled(BLINK_RISE_MS) * FS_HZ / 1000UL;
        if (w > RING - 60) w = RING - 60;
        float lo = zPk;
        for (uint32_t k = 0; k <= w && k <= zPkN - eyeStartN; ++k) lo = fminf(lo, ringAt(zPkN - k));
        zRise = zPk - lo;
        zBase = levelBase;
      }
      zLo = v;
    }
  } else {
    if (v < zLo) zLo = v;
    if (v - zLo > fmaxf(rev, zOpen ? 0.30f * (zPk - zLo) : 0.0f)) {
      if (zOpen) blinkMeasured();
      zUp = true;
      zHi = v;
      zHiN = sampleIndex;
    }
  }
  if (downHave) {
    downLo = fminf(downLo, v);
    if (v - downLo >= DOWN_BACK * down.fall) {      // down and straight back up: a blink
      downHave = false;
      backUntilN = sampleIndex + scaled(200) * FS_HZ / 1000UL;
      down.size = fmaxf(down.size, DOWN_GAIN * down.fall * me.blinkSize / me.blinkFall);
      down.peak = me.blinkPeak;
      blinkCandidate(down);
    } else if (sampleIndex - downN > scaled(DOWN_BACK_MS) * FS_HZ / 1000UL) {
      downHave = false;
      blinkCandidate(down);
    }
  }
  uint32_t fw = scaled(BLINK_FALL_MS) * FS_HZ / 1000UL;
  if (fw > RING - 60) fw = RING - 60;               // calBlink() also looks 38 samples before the peak
  if (zOpen && sampleIndex - zPkN >= fw) blinkMeasured();
  if (candHave && since(cand.peakMs) >= BLINK_COMMIT_MS) {
    candHave = false;
    if (!biteIn && biteOnCnt < JAW_HOT_N && !(jawHotEver && (int32_t)(jawHotMs - cand.peakMs) > 0)) onBlink(cand);
  }
  calmRun = (fabsf(v) < fmaxf(0.35f * me.blinkSize, 2.2f * eyeNoise()) && !biteIn && biteOnCnt == 0) ? (uint16_t)(calmRun < 60000 ? calmRun + 1 : calmRun) : (uint16_t)0;
}

// resting noise: only counts while nothing happens
static float restE[520], restL[520], restV[520], restH[520];
static uint16_t restN = 0;
static uint32_t calMs = 0;
static float pct(float *v, uint16_t n, float f) {
  if (n == 0) return 0.0f;
  const uint16_t k = (uint16_t)(f * (float)(n - 1));
  std::nth_element(v, v + k, v + n);
  return v[k];
}
static void noiseSample() {
  if (padFault() || onRail || since(clipHMs) < 300 || before(deafUntilMs) || before(eyeDeafUntilMs)) return;
  if (calPhase == CAL_REST) {
    if (since(calMs) < 1000 || restN >= 520 || (restN == 0 && calmRun < 40 && since(calMs) < 4000)) return;
    restE[restN] = fabsf(chV.eye);
    restL[restN] = fabsf(chV.level - levelBase);
    restV[restN] = chV.emg;
    restH[restN] = chH.emg;
    ++restN;
    return;
  }
  if (calPhase != CAL_OFF || calmRun < 256 || holdOn || lockState == LOCK_RELEASE || pendKind != 0 || glitchH > 0.0f || glitchV > 0.0f) return;
  nzEye.add(fabsf(chV.eye));
  nzLvl.add(fabsf(chV.level - levelBase));
  nzV.add(chV.emg);
  if (!satH) nzH.add(chH.emg);
}

// =============================================================================
// 15. SAFETY LOCK: eyes squeezed shut for 3 s = unlock
// =============================================================================
static const uint32_t HOLD_MS = 3000;
static void lockNow(const char *why) {
  lockState = LOCK_LOCKED;
  holdOn = false;
  holdTicked = false;
  clearPending();
  if (moving) stopAll(); else radioSend('S');
  say("[LOCK] LOCKED (%s) - close your eyes firmly for 3 s to unlock\n", why);
  buzz(BZ_LOCK);
}
static void lockOpen(const char *why, uint32_t grace) {
  lockState = LOCK_ACTIVE;
  clearPending();
  talking = false;
  graceMs = nowMs() + grace;
  activeMs = lastCmdMs = nowMs();
  readyShown = false;
  say("[LOCK] ACTIVE (%s) - wait for READY\n", why);
}
static void lockSample(float vE, float hE) {
  lockV += (vE - lockV) / 38.0f;
  lockH += (hE - lockH) / 38.0f;
  const float cn = me.closeNeed > 0.0f ? me.closeNeed : (me.closeOff ? 0.0f : 77.0f);
  if (!buzzing() && (cn <= 0.0f || fabsf(chV.eye) >= cn)) eyeMoveMs = nowMs();    // the lid moved
  if (foreSteady.add(vE) && lockState != LOCK_RELEASE && !(holdOn && closeSeen)) foreTone = foreSteady.level();       // not while you squeeze
  if (calPhase != CAL_OFF || lockState == LOCK_ACTIVE) return;
  if (padFault()) {                                 // without the temples a held bite looks like closed eyes: no unlocking
    holdOn = holdTicked = false;
    if (since(hintMs) >= 3000) { hintMs = nowMs(); say("[LOCK] %s electrode is off - press it on first\n", satV ? "forehead" : "temple"); }
    return;
  }
  const bool clip = onRail;
  const float need = unlockNeed(), keep = 0.8f * need;
  const bool eyes = !clip && vE > ((holdOn && closeSeen) ? keep : need) && lockV >= me.unlockRatio * lockH &&
                    (me.unlockHMax <= 0.0f || lockH < me.unlockHMax);
  const bool bite = me.unlockBite && !satH && hE > ((holdOn && holdBite) ? 0.8f : 1.0f) * biteHoldNeed();

  if (lockState == LOCK_RELEASE) {                 // unlocked: wait until the eyes are open and relaxed
    const bool relaxed = holdBite ? hE < 0.5f * biteHoldNeed() : vE < fmaxf(fmaxf(0.5f * need, 1.4f * nzV.q + 4.0f), fminf(1.5f * foreTone, 0.6f * holdAvg));   // (back at the frown from before)
    relCount = (relaxed && !clip) ? (uint16_t)(relCount + 1) : (uint16_t)0;
    if (relCount >= 64 || since(releaseMs) >= 2500) { eyeReset(); lockOpen(holdBite ? "3 s bite" : "3 s eye squeeze", 700); }
    return;
  }
  if (!(eyes || bite)) {
    const bool part = !clip && vE > 0.4f * need;
    if (!part) partMs = nowMs();
    const bool frown = vE <= need && need > me.unlockLevel && foreTone > 0.5f * vE;
    if (part && since(partMs) >= 400 && since(hintMs) >= (frown ? 3000UL : 1000UL)) {
      hintMs = nowMs();
      if (frown) say("[LOCK] your forehead is tense (%.0f) - relax it, or squeeze your eyes harder than %.0f\n", (double)vE, (double)need);
      else if (me.unlockHMax > 0.0f && lockH >= me.unlockHMax && vE > need) say("[LOCK] relax your jaw, close only your eyes\n");
      else if (vE <= need) say("[LOCK] a bit firmer: %.0f, needs %.0f\n", (double)vE, (double)need);
      else say("[LOCK] looks like a clench - relax the jaw, close only your eyes\n");
    }
    if (holdOn && ++holdGap > 31) {
      if (holdTicked && since(holdMs) >= 1000) { say("[LOCK] let go after %.1f s - hold it for 3 s\n", (double)since(holdMs) / 1000.0); buzz(BZ_NO); }
      holdOn = false;
      holdTicked = false;
      holdGap = 0;
    }
    return;
  }
  if (!holdOn) {
    holdOn = true;
    holdMs = nowMs();
    holdSec = 0;
    holdTicked = false;
    holdBite = bite && !eyes;
    closeSeen = holdBite || since(eyeMoveMs) <= 400;
    closeHinted = false;
    holdSum = 0.0f;
    holdN = 0;
  }
  holdGap = 0;
  const uint32_t held = since(holdMs);
  if (closeSeen) { holdSum += holdBite ? hE : vE; ++holdN; }
  if (!closeSeen && held <= 450 && eyeMoveMs == nowMs()) closeSeen = true;
  if (!closeSeen) {
    if (held >= 1500 && !closeHinted) { closeHinted = true; say("[LOCK] forehead only - close your EYES (a frown does not unlock)\n"); }
    return;
  }
  if (held < 300) return;
  if (!holdTicked) { holdTicked = true; buzz(BZ_TICK); say("[LOCK] holding ... keep your eyes closed\n"); }
  if (held < HOLD_MS) {
    if (held / 1000UL > holdSec) { holdSec = (uint8_t)(held / 1000UL); say("[LOCK] %u s\n", (unsigned)holdSec); buzz(BZ_TICK); }
    return;
  }
  const float avg = holdN ? holdSum / (float)holdN : 0.0f, avgNeed = holdBite ? me.biteAvg : me.unlockAvg;
  holdOn = false;
  holdTicked = false;
  if (avgNeed > 0.0f && avg < avgNeed) {           // a yawn or a squint holds much weaker than your squeeze
    say("[LOCK] too gentle (%.0f, needs %.0f) - close your eyes FIRMLY\n", (double)avg, (double)avgNeed);
    buzz(BZ_NO);
    return;
  }
  lockState = LOCK_RELEASE;
  holdAvg = avg;
  releaseMs = nowMs();
  relCount = 0;
  say("[LOCK] UNLOCKED - open your eyes%s\n", holdBite ? ", relax your jaw" : "");
  buzz(BZ_OPEN);
}
static void lockService() {
  if (sysMode != MODE_RUN || calPhase != CAL_OFF) return;
  if (!SAFETY_LOCK && lockState == LOCK_LOCKED && !padFault()) { lockOpen("lock is switched off", 500); return; }
  if (lockState == LOCK_LOCKED && !holdOn && since(reminderMs) >= 10000) {
    reminderMs = nowMs();
    say("[LOCK] still LOCKED - close your %s for 3 s\n", me.unlockBite ? "teeth firmly (bite and hold)" : "eyes firmly");
  }
  if (lockState != LOCK_ACTIVE) return;
  if (!readyShown) {
    if ((before(graceMs) || calmRun < 10) && since(activeMs) < 3000) { lastCmdMs = nowMs(); return; }
    readyShown = true;
    lastCmdMs = nowMs();
    say("[LOCK] READY - drive now\n");
    buzz(BZ_OK);
  }
  if (!SAFETY_LOCK || moving || cooling || queued != MV_NONE || pendKind != 0 || biteIn || biteOnCnt || candHave || downHave) return;
  if (zOpen && zPk - zLo > 0.4f * me.blinkSize) return;                    // a blink is being measured
  if (since(lastCmdMs) >= RELOCK_MS) lockNow("no command for 3 s");
}

// =============================================================================
// 16. CALIBRATION
// =============================================================================
static const uint8_t CAL_N = 5;
static uint8_t calTry = 0, calGot = 0, calAsked = 0;
static bool calWait = false, calWinOpen = false, calHave = false, calSaved = false, calPaused = false;
static uint32_t calPauseMs = 0;
static uint8_t sqTry = 0, sqSlips = 0, calRedo = 0;
static uint16_t winCutV = 0, winCutH = 0;          // samples of this bite window that were cut off
static bool winWasCut[2] = {false, false};
static uint32_t calOpenMs = 0;
static float sideVotes = 0.0f;                     // blinks that go up first (+) or down first (-), big ones count more
static uint8_t sideUp = 0, sideTurns = 0;
static uint32_t calPromptMs = 0, calNextMs = 0, calCandMs = 0, readyMs = 0;
static Blink calBest, calB[CAL_N];
static float calScore = 0;
static float calBV[CAL_N], calBH[CAL_N], calBestV = 0, calBestH = 0;     // eyelid muscle during your blinks
static float winV[900], winH[900], tmp[1300];
static uint16_t winN = 0;
static float calCV[CAL_N], calCH[CAL_N], calCM[CAL_N], calLen[CAL_N];     // jaw muscle during your clenches
static Profile oldMe;
// squeeze
static float sqRV[600], sqRH[600], sqV[1300], sqR[1300], sqH[1300];
static uint16_t sqRn = 0, sqN = 0;
static uint8_t sqSec = 0xFF;
static float sqClose1 = 0, sqClose2 = 0, sqRestEye = 0;

static float med5(const float *v) { float s[CAL_N]; for (uint8_t i = 0; i < CAL_N; ++i) s[i] = v[i]; std::sort(s, s + CAL_N); return s[2]; }
static float low5(const float *v) { float s[CAL_N]; for (uint8_t i = 0; i < CAL_N; ++i) s[i] = v[i]; std::sort(s, s + CAL_N); return s[1]; }   // 2nd lowest
static float high5(const float *v) { float s[CAL_N]; for (uint8_t i = 0; i < CAL_N; ++i) s[i] = v[i]; std::sort(s, s + CAL_N); return s[3]; }  // 2nd highest

static void calBegin() {
  const uint8_t f = me.flipV;
  factoryProfile();
  me.flipV = f;                                     // first guess: the same way round as last time
  sideVotes = 0.0f;
  sideUp = sideTurns = 0;
  calPhase = CAL_REST;
  calMs = nowMs();
  restN = 0;
  calGot = calAsked = calRedo = 0;
  calDailyN = 0;
  calWinOpen = false;
  clearPending();
  say("\n[AUTO] ===== CALIBRATION %u/2 - the car will not move =====\n", (unsigned)calTry);
  say("[AUTO] sit still, eyes open, jaw relaxed ...\n");
}
static void calStart(const char *why) {
  if (sysMode != MODE_RUN || satV || satH) { calWait = true; readyMs = nowMs(); return; }
  calWait = false;
  if (moving) stopAll();
  if (lockState != LOCK_LOCKED) lockNow("calibration");
  if (calPhase == CAL_OFF) { oldMe = me; calSaved = calibrated; }            // started again half-way: keep the real old one
  calTry = 1;
  say("[AUTO] started (%s)\n", why);
  calBegin();
}
static void calCancel() {
  if (calPhase == CAL_OFF && !calWait) return;
  calWait = calPaused = false;
  if (calPhase != CAL_OFF) me = oldMe;
  calPhase = CAL_OFF;
  say("[AUTO] skipped - using %s\n", !calibrated ? "the factory settings" : profileSaved ? "your saved calibration" : "your last calibration (not saved)");
  lockNow("start");
}
static uint32_t profileCheck(const Profile &p) {    // FNV-1a over all bytes before 'check'
  const uint8_t *b = (const uint8_t *)&p;
  uint32_t h = 2166136261UL;
  for (size_t i = 0; i < offsetof(Profile, check); ++i) h = (h ^ b[i]) * 16777619UL;
  return h;
}
static bool in(float v, float lo, float hi) { return isfinite(v) && v >= lo && v <= hi; }
static bool profileOk(const Profile &p) {
  return p.magic == PROFILE_MAGIC && p.check == profileCheck(p) && in(p.blinkSize, 20, 4000) && in(p.blinkFall, 20, 4000) &&
         in(p.blinkPeak, 5, 4000) && in(p.blinkSpeed, 0.5f, 3) && in(p.jawOn, 5, 2000) && in(p.jawTypical, 5, 4000) &&
         p.jawSrc <= SRC_BOTH && p.flipV <= 1 && p.biteMs >= 30 && p.biteMs <= 4000 && in(p.unlockLevel, 5, 2000) && in(p.unlockRatio, 0, 100) &&
         in(p.unlockHMax, 0, 4000) && in(p.unlockAvg, 0, 2000) && in(p.closeNeed, 0, 4000) && p.closeOff <= 1 && p.unlockBite <= 1 &&
         in(p.biteLevel, 0, 4000) && in(p.biteAvg, 0, 4000);
}
static void calSave() {
  me.check = profileCheck(me);
  bool ok = false;
  if (prefs.begin("neurox14", false)) { ok = prefs.putBytes("me", &me, sizeof(me)) == sizeof(me); prefs.end(); }
  profileSaved = ok;
  if (!ok) say("[WARN] the calibration could not be saved - it works until you switch off\n");
}
static bool calLoad() {
  Profile p;
  memset(&p, 0, sizeof(p));
  bool ok = false;
  if (prefs.begin("neurox14", true)) {              // read only (fails on a brand-new board: factory values)
    ok = prefs.getBytesLength("me") == sizeof(p) && prefs.getBytes("me", &p, sizeof(p)) == sizeof(p);
    turnMs = prefs.getUInt("turn", TURN_PULSE_MS);
    blinkGain = (float)prefs.getUInt("bgain", 100) / 100.0f;
    jawGain = (float)prefs.getUInt("jgain", 100) / 100.0f;
    prefs.end();
  }
  if (turnMs < 100 || turnMs > 1000) turnMs = TURN_PULSE_MS;
  if (!in(blinkGain, 0.5f, 1.5f)) blinkGain = 1.0f;
  if (!in(jawGain, 0.5f, 2.0f)) jawGain = 1.0f;
  ok = ok && profileOk(p);
  if (ok) me = p;
  return ok;
}
static void calDone(bool squeezeOk, bool good, bool usable) {
  calPhase = CAL_OFF;
  if (!good && calTry < 2) {
    say("[AUTO] not clear enough - once more\n");
    buzz(BZ_NO);
    ++calTry;
    calBegin();
    return;
  }
  if (good || (usable && !calSaved)) {
    me.unlockBite = squeezeOk ? 0 : 1;
    calibrated = true;
    if (good) calSave(); else profileSaved = false;
    say("[AUTO] result: calibrated for you%s\n", profileSaved ? " (saved)" : good ? " (NOT saved: flash error)" : ", but not perfect (NOT saved, only until you switch off) - check the electrodes if it misses you");
  } else if (calSaved) {
    me = oldMe;
    say("[AUTO] result: not clear - using your last good calibration\n");
  } else {
    factoryProfile();
    calibrated = false;
    say("[AUTO] result: not clear - using factory settings. Check the electrodes, then press BOOT for 1.5 s\n");
  }
  if (blinkGain != 1.0f || jawGain != 1.0f)
    say("[AUTO] note: your own levels stay on: blink x%.2f, clench x%.1f (key 0 = back to normal)\n", (double)blinkGain, (double)jawGain);
  say("[AUTO] done - to unlock %s for 3 s\n", me.unlockBite ? "BITE AND HOLD" : "close your eyes firmly");
  dailyN = 0;
  dailyBlink = 0.0f;
  for (uint8_t i = 0; i < calDailyN; ++i) dailyAdd(calDaily[i]);
  eyeReset();
  lockNow("calibration finished");
  reminderMs = nowMs();
}

// ---- one BLINK / CLENCH answer ----
static void calBlink(const Blink &b, uint32_t peakN) {
  if (!calWinOpen || (int32_t)(b.peakMs - calPromptMs) < 120) return;
  const float score = 0.4f * b.rise + 0.6f * b.fall;   // (the way back up after a blink has a big rise but a small fall)
  if (b.size < fmaxf(3.0f * nzEye.q, 40.0f) || (calHave && score <= calScore)) return;
  calScore = score;
  calBest = b;
  calHave = true;
  calCandMs = nowMs();
  calBestV = calBestH = 0.0f;
  for (int32_t k = -38; k <= 38; ++k) {
    const uint32_t n = peakN + (uint32_t)k;
    if ((int32_t)(sampleIndex - n) < 0) break;
    calBestV = fmaxf(calBestV, jRingV[n % RING]);
    calBestH = fmaxf(calBestH, jRingH[n % RING]);
  }
}
static float biteStrength(const float *a) {        // typical strength during the bite: 40th percentile of its strong part
  float pk = 0.0f;
  for (uint16_t i = 0; i < winN; ++i) pk = fmaxf(pk, a[i]);
  uint16_t n = 0;
  for (uint16_t i = 0; i < winN; ++i) if (a[i] > 0.4f * pk) tmp[n++] = a[i];
  return pct(tmp, n, 0.40f);
}
static float biteLength() {
  float pk = 0.0f;
  for (uint16_t i = 0; i < winN; ++i) pk = fmaxf(pk, fmaxf(winV[i], winH[i]));
  uint16_t best = 0, run = 0, gap = 0;
  for (uint16_t i = 0; i < winN; ++i) {
    if (fmaxf(winV[i], winH[i]) >= 0.4f * pk) { run = (uint16_t)(run + gap + 1); gap = 0; best = std::max(best, run); }
    else if (run > 0 && ++gap > 15) run = gap = 0;
  }
  return (float)best * 1000.0f / FS_F;
}
// Which way round are the forehead electrodes? A blink goes up first, then back down.
static float blinkSide() {                         // + or - its size
  if (winN < 40) return 0.0f;
  uint16_t c = 0, hi, lo;
  for (uint16_t i = 1; i < winN; ++i) if (fabsf(winV[i]) > fabsf(winV[c])) c = i;            // its strongest moment
  const uint16_t a = c > 77 ? (uint16_t)(c - 77) : (uint16_t)0, b = c + 77 < winN ? (uint16_t)(c + 77) : (uint16_t)(winN - 1);
  hi = lo = c;
  for (uint16_t i = a; i <= b; ++i) { if (winV[i] > winV[hi]) hi = i; if (winV[i] < winV[lo]) lo = i; }
  const float up = fmaxf(winV[hi], 0.0f), dn = fmaxf(-winV[lo], 0.0f);
  const bool upFirst = up > 3.0f * dn || (dn <= 3.0f * up && hi < lo);
  return upFirst ? fmaxf(up, dn) : -fmaxf(up, dn);
}
static void calFinishGestures();
static void calNext() {
  if (calPhase == CAL_BLINK) {
    float z[CAL_N], f[CAL_N], h[CAL_N];
    for (uint8_t i = 0; i < CAL_N; ++i) { z[i] = calB[i].size; f[i] = calB[i].fall; h[i] = calB[i].peak; }
    me.blinkSize = med5(z);
    me.blinkFall = med5(f);
    me.blinkPeak = med5(h);
    calPhase = CAL_CLENCH;
    calGot = calAsked = 0;
    calNextMs = nowMs() + 1000;
    say("[AUTO] good. Now your jaw.\n");
  } else calFinishGestures();
}
static void calCloseWindow() {
  calWinOpen = false;
  calNextMs = nowMs() + 600;
  lightCueUntilMs = nowMs();
  // Cut off (cable moved?): not measured properly, ask again. The forehead is only the helper signal, and a very strong
  // bite can cut it every time, so it gets 2 extra tries, the temples 8.
  if (calPhase == CAL_CLENCH && ((winCutH > 0 && calRedo < 8) || (winCutV > 0 && calRedo < 2))) {
    ++calRedo;
    if (calAsked > 0) --calAsked;
    say("[AUTO] the %s signal was cut off (cable moved?) - same again\n", winCutH > 0 ? "temple" : "forehead");
    return;
  }
  if (calPhase == CAL_CLENCH && winCutH > 0) say("[AUTO] WARNING: the temple signal is cut off every time - tape the cable down and calibrate again\n");
  if (calPhase == CAL_CLENCH) {
    float pkV = 0.0f, pkH = 0.0f;
    for (uint16_t i = 0; i < winN; ++i) { pkV = fmaxf(pkV, winV[i]); pkH = fmaxf(pkH, winH[i]); }
    calHave = pkH > 2.2f * nzH.q + 8.0f || pkV > 2.2f * nzV.q + 8.0f;
    if (calHave && biteLength() < 50.0f) calHave = false;
  }
  if (calHave && calPhase == CAL_BLINK) {
    const float v = blinkSide();
    sideVotes += v;
    if (v > 0.0f) ++sideUp;
    // the first two, or all five together, are upside down: turn the signal around and start the blinks again
    if (sideVotes < 0.0f && ((calGot == 1 && sideUp == 0) || calGot == CAL_N - 1) && sideTurns < 3) {
      ++sideTurns;
      sideVotes = 0.0f;
      sideUp = 0;
      me.flipV ^= 1;
      calGot = calAsked = 0;
      calNextMs = nowMs() + 1500;
      say("[AUTO] your forehead electrodes are the other way round - no problem, the signal is turned around. Blinks again:\n");
      return;
    }
  }
  if (calHave) {
    if (calPhase == CAL_BLINK) {
      calB[calGot] = calBest;
      calBV[calGot] = calBestV;
      calBH[calGot] = calBestH;
      say("[AUTO] got it %u/%u (size %.0f)\n", (unsigned)(calGot + 1), (unsigned)CAL_N, (double)calBest.size);
    } else {
      calCV[calGot] = biteStrength(winV);
      calCH[calGot] = biteStrength(winH);
      for (uint16_t i = 0; i < winN; ++i) winV[i] = fmaxf(winV[i], winH[i]);
      calCM[calGot] = biteStrength(winV);
      calLen[calGot] = biteLength();
      say("[AUTO] got it %u/%u (temples %.0f, forehead %.0f, %.0f ms)\n", (unsigned)(calGot + 1), (unsigned)CAL_N,
          (double)calCH[calGot], (double)calCV[calGot], (double)calLen[calGot]);
    }
    ++calGot;
    buzz(BZ_OK);
  } else say("[AUTO] nothing seen - again\n");
  if (calGot >= CAL_N) { calNext(); return; }
  if (calAsked < 9) return;
  if (calGot >= 3) {                                // enough: repeat the ones we have
    for (uint8_t i = calGot, k = 0; i < CAL_N; ++i, ++k) {
      if (calPhase == CAL_BLINK) { calB[i] = calB[k]; calBV[i] = calBV[k]; calBH[i] = calBH[k]; }
      else { calCV[i] = calCV[k]; calCH[i] = calCH[k]; calCM[i] = calCM[k]; calLen[i] = calLen[k]; }
    }
    calNext();
    return;
  }
  say("[AUTO] could not see your %s - check the electrodes\n", calPhase == CAL_BLINK ? "blinks (forehead pill = GPIO 1)" : "clenches (temple pill = GPIO 4)");
  calDone(false, false, false);
}
// An electrode slips during calibration: wait until it is back, then repeat what it spoiled. Nothing
// measured with a loose electrode gets into your levels.
static void squeezeFinish();
static void squeezeBegin() {
  calPhase = CAL_SQUEEZE;
  calMs = nowMs() + 1800;
  sqRn = sqN = 0;
  sqSec = 0xFF;
  sqClose1 = sqClose2 = sqRestEye = 0.0f;
  say("[AUTO] last step: relax, eyes open ...\n");
}
static bool calPause() {
  if (satV || satH) {
    if (!calPaused || since(calPauseMs) >= 4000) {
      calPauseMs = nowMs();
      say("[AUTO] waiting: the %s electrode is off - press it on (or press BOOT to use your saved calibration)\n", satV ? "forehead" : "temple");
    }
    if (calPhase != CAL_OFF && calWinOpen) { calWinOpen = false; if (calAsked > 0) --calAsked; }
    calPaused = true;
    lightCueUntilMs = nowMs();
    return true;
  }
  if (calPaused && before(deafUntilMs)) return true;
  if (!calPaused) return false;
  calPaused = false;
  say("[AUTO] good, going on\n");
  if (calPhase == CAL_REST) { calMs = nowMs(); restN = 0; }
  if (calPhase == CAL_BLINK || calPhase == CAL_CLENCH) calNextMs = nowMs() + 1000;
  if (calPhase == CAL_SQUEEZE) {
    if (++sqSlips <= 3) squeezeBegin();
    else { say("[AUTO] the signal keeps cutting out while you squeeze - unlocking by bite instead\n"); sqN = 0; squeezeFinish(); return true; }
  }
  return false;
}
// One more sample for the bite window. A cut-off signal keeps the value from just before it was cut (the last 30 ms
// before that are already disturbed, so they are replaced too).
static void holdWindow(float *w, bool cut, uint16_t &cuts, float v, float rest) {
  if (!cut) { w[winN] = v; return; }
  if (cuts == 0 || !winWasCut[w == winH]) {
    const float good = winN > 8 ? w[winN - 8] : rest;
    for (uint16_t k = 1; k < 8 && k <= winN; ++k) w[winN - k] = good;
  }
  w[winN] = winN ? w[winN - 1] : rest;
  ++cuts;
}
static void calSample() {
  if ((calWait && since(readyMs) >= 800) || calPhase != CAL_OFF) { if (calPause()) return; }
  if (calWait && since(readyMs) >= 800) { calStart("power-on"); return; }
  if (calPhase == CAL_REST) {
    if (restN < 520 && since(calMs) < 7000) return;
    if (restN >= 256) {
      nzEye.q = pct(restE, restN, nzEye.p);
      nzLvl.q = pct(restL, restN, nzLvl.p);
      nzV.q = pct(restV, restN, nzV.p);
      nzH.q = pct(restH, restN, nzH.p);
      nzEye.n = nzLvl.n = nzV.n = nzH.n = 2560;
    }
    say("[AUTO] resting noise: eye %.0f, forehead %.0f, temples %.0f\n", (double)nzEye.q, (double)nzV.q, (double)nzH.q);
    if (nzEye.q > 60.0f || nzH.q > 60.0f) say("[AUTO] WARNING: very noisy. Press the electrodes on firmly, unplug the laptop charger\n");
    else if (chH.swing > 150.0f || chV.swing > 150.0f) say("[AUTO] note: strong mains hum (temples %.0f, forehead %.0f). It still works - better: no charger, away from power cables\n", (double)chH.swing, (double)chV.swing);
    calPhase = CAL_BLINK;
    me.blinkSpeed = 2.0f;                           // measure with wide windows
    calNextMs = nowMs();
    return;
  }
  if (calPhase != CAL_BLINK && calPhase != CAL_CLENCH) return;
  if (!calWinOpen) {
    if (before(calNextMs) || (calmRun < 40 && since(calNextMs) < 2500)) return;
    calWinOpen = true;
    calHave = false;
    calPromptMs = nowMs();
    winN = winCutV = winCutH = 0;
    winWasCut[0] = winWasCut[1] = false;
    calOpenMs = nowMs();
    ++calAsked;
    if (calPhase == CAL_BLINK) { say("[AUTO] BLINK now - once, firmly (%u/%u)\n", (unsigned)(calGot + 1), (unsigned)CAL_N); cue(L_BLINK, 2600); }
    else { say("[AUTO] CLENCH now - bite once, then relax (%u/%u)\n", (unsigned)(calGot + 1), (unsigned)CAL_N); cue(L_CLENCH, 3400); }
    buzz(BZ_GO);
    return;
  }
  const uint32_t open = since(calPromptMs);
  if (calPhase == CAL_BLINK) {
    if (before(eyeDeafUntilMs)) {                   // cut signal: this prompt starts over, but not for ever
      if (since(calOpenMs) >= 8000) {
        say("[AUTO] the forehead signal has spikes - press those pads on and keep the cable still\n");
        calHave = false;
        calCloseWindow();
        return;
      }
      longer(calPromptMs, 0);
      cue(L_BLINK, 2600);
      winN = 0;
    } else if (open >= 120 && winN < 900) winV[winN++] = chV.eye;            // for blinkSide()
    if (calHave && since(calCandMs) >= 500 && calBest.size >= fmaxf(5.0f * nzEye.q, 120.0f)) { calCloseWindow(); return; }
    if (open >= 2600 && !zOpen) calCloseWindow();
    return;
  }
  if (winN < 900) {                                 // while a channel is clipped (and just after), keep its last good value
    const bool cv = since(clipVMs) < 150, ch = since(clipHMs) < 150;
    holdWindow(winV, cv, winCutV, chV.jaw, nzV.q);
    holdWindow(winH, ch, winCutH, chH.jaw, nzH.q);
    winWasCut[0] = cv;
    winWasCut[1] = ch;
    ++winN;
  }
  float pkV = 0.0f, pkH = 0.0f;
  if ((winN & 15u) == 0) {                          // bite over? (relaxed for 0.3 s)
    for (uint16_t i = 0; i < winN; ++i) { pkV = fmaxf(pkV, winV[i]); pkH = fmaxf(pkH, winH[i]); }
    if (pkH > 3.0f * nzH.q + 12.0f || pkV > 3.0f * nzV.q + 12.0f) {
      const bool h = pkH - nzH.q > pkV - nzV.q;
      const float *a = h ? winH : winV;
      const float pk = h ? pkH : pkV, nz = h ? nzH.q : nzV.q;
      uint16_t q = 0;
      for (int i = (int)winN - 1; i >= 0 && a[i] < nz + 0.3f * (pk - nz) + 3.0f; --i) ++q;
      if (q >= 77 && q < winN) { calCloseWindow(); return; }
    }
  }
  if (open >= 3400) calCloseWindow();
}

// ---- 5 blinks + 5 clenches -> your levels ----
static uint8_t calBlinkOk = 0, calBiteOk = 0;
static bool calApart = false;
static void calFinishGestures() {
  float s[CAL_N], r[CAL_N], t[CAL_N], h[CAL_N];
  for (uint8_t i = 0; i < CAL_N; ++i) { s[i] = calB[i].size; r[i] = calB[i].fall; t[i] = calB[i].t60; h[i] = calB[i].peak; }
  me.blinkSize = med5(s);
  me.blinkFall = med5(r);
  me.blinkPeak = med5(h);
  me.blinkSpeed = fminf(fmaxf(med5(t) / (float)BLINK_T60_MS, 1.0f), 2.2f);
  me.biteMs = (uint16_t)med5(calLen);
  // which muscle signal separates YOUR clenches best from YOUR blinks?
  float bM[CAL_N];
  for (uint8_t i = 0; i < CAL_N; ++i) bM[i] = fmaxf(calBV[i], calBH[i]);
  const float *bl[3] = {calBH, calBV, bM}, *cl[3] = {calCH, calCV, calCM};
  const float nz[3] = {nzH.q, nzV.q, fmaxf(nzH.q, nzV.q)}, pref[3] = {1.25f, 1.0f, 1.05f};
  float best = 0.0f;
  for (uint8_t k = 0; k < 3; ++k) {
    const float lo = fmaxf(high5(bl[k]), 1.8f * nz[k] + 5.0f), hi = low5(cl[k]);
    if (hi / lo * pref[k] <= best) continue;
    best = hi / lo * pref[k];
    me.jawSrc = k;
    me.jawTypical = med5(cl[k]);
    float on = sqrtf(lo * hi);
    on = fminf(on, 0.50f * hi);
    me.jawOn = fmaxf(on, fminf(1.2f * lo, 0.75f * hi));
    calApart = hi >= 1.5f * lo;
  }
  calBlinkOk = calBiteOk = 0;
  for (uint8_t i = 0; i < CAL_N; ++i) {
    if (s[i] >= 0.65f * me.blinkSize) ++calBlinkOk;
    if (cl[me.jawSrc][i] >= 1.1f * me.jawOn) ++calBiteOk;
  }
  static const char *const src[] = {"temples", "forehead", "both"};
  say("[AUTO] your blink: size %.0f, speed x%.1f | your clench: %.0f on %s, %u ms, starts at %.0f\n", (double)me.blinkSize,
      (double)me.blinkSpeed, (double)me.jawTypical, src[me.jawSrc], (unsigned)me.biteMs, (double)me.jawOn);
  if (!calApart) say("[AUTO] WARNING: your clench is hardly stronger than your blink - move the temple pads onto the muscle\n");
  sqTry = 1;
  sqSlips = 0;
  squeezeBegin();
}

// ---- unlock squeeze: 3 s relax, 3 s closed, 3 s relax, 3 s closed ----
static void squeezeFinish() {
  // relaxed level: from this step, or (too few clean samples) 1.4 x the median of the 'sit still' step
  const float restVq = sqRn >= 150 ? pct(sqRV, sqRn, 0.90f) : 1.4f * nzV.q, restHq = sqRn >= 150 ? pct(sqRH, sqRn, 0.90f) : 1.4f * nzH.q;
  const float sv = pct(sqV, sqN, 0.45f), sr = pct(sqR, sqN, 0.45f), sh = pct(sqH, sqN, 0.75f);
  float ratio[CAL_N];
  for (uint8_t i = 0; i < CAL_N; ++i) ratio[i] = calCV[i] / fmaxf(calCH[i], 1.0f);
  const float cH = med5(calCH), cR = fmaxf(high5(ratio) * 1.1f, 0.05f);
  me.biteLevel = fminf(fmaxf(fmaxf(0.5f * cH, 2.5f * restHq), 30.0f), 0.6f * cH);
  me.biteAvg = 0.40f * cH;
  const bool good = calApart && calBlinkOk >= 4 && calBiteOk >= 4, usable = calBlinkOk >= 3 && calBiteOk >= 3;
  if (sv < 2.0f * restVq || sv < 30.0f || 0.6f * sv < 1.3f * restVq) {
    if (sqN == 0) say("[AUTO] no clean eye squeeze - unlock = bite and hold 3 s\n");
    else say("[AUTO] eye squeeze too weak to see (%.0f, relaxed %.0f) - unlock = bite and hold 3 s\n", (double)sv, (double)restVq);
    calDone(false, good, usable);
    return;
  }
  // 30 is easy to hold for 3 s; more only if your forehead is noisy; never above 60 % of your squeeze.
  // (A stronger squeeze does not make it harder to unlock: too gentle holds are caught by unlockAvg.)
  me.unlockLevel = fminf(fmaxf(30.0f, 3.5f * restVq), 0.60f * sv);
  me.unlockAvg = 0.35f * sv;
  me.unlockRatio = (sr >= 1.6f * cR) ? fminf(3.0f * cR, sqrtf(sr * cR)) : 0.0f;              // a clench can never unlock
  const float shr = fmaxf(sh, 1.0f);
  me.unlockHMax = (me.unlockRatio <= 0.0f && cH >= 2.5f * shr) ? sqrtf(shr * cH) : 0.0f;
  const float mv = fminf(sqClose1, sqClose2);
  me.closeOff = !(mv >= 1.5f * fmaxf(sqRestEye, 1.0f) && mv >= 40.0f);
  me.closeNeed = me.closeOff ? 0.0f : fminf(fmaxf(0.5f * mv, 1.3f * sqRestEye), 0.6f * mv);   // your closing must always reach it
  say("[AUTO] your eye squeeze: %.0f (relaxed %.0f), unlock above %.0f\n", (double)sv, (double)restVq, (double)me.unlockLevel);
  calDone(true, good, usable);
}
static void squeezeSample() {
  if (calPhase != CAL_SQUEEZE || calPaused || before(calMs)) return;
  const bool clean = !onRail && since(clipVMs) >= 150 && since(clipHMs) >= 150;     // clipped moments do not count
  const uint32_t t = since(calMs);
  const float a = fabsf(chV.eye);
  if (!buzzing() && clean) {
    if (t >= 2700 && t < 4800) sqClose1 = fmaxf(sqClose1, a);
    if (t >= 8700 && t < 10800) sqClose2 = fmaxf(sqClose2, a);
    if (t >= 1000 && t < 2700) sqRestEye = fmaxf(sqRestEye, a);
  }
  if (clean && t >= 1000 && t < 3000 && sqRn < 600) { sqRV[sqRn] = chV.emg; sqRH[sqRn] = chH.emg; ++sqRn; }
  if (clean && ((t >= 3500 && t < 6000) || (t >= 9500 && t < 12000)) && sqN < 1300) {
    sqV[sqN] = chV.emg;
    sqR[sqN] = lockV / fmaxf(lockH, 1.0f);
    sqH[sqN] = lockH;
    ++sqN;
  }
  const uint8_t s = (uint8_t)(t / 1000UL);
  if (s != sqSec && s < 12) {
    sqSec = s;
    if (s == 3 || s == 9) { say("[AUTO] CLOSE your eyes firmly, count to 4 (%u/2)\n", s == 3 ? 1u : 2u); cue(L_CLOSE, 3000); buzz(BZ_GO); }
    if (s == 6) { say("[AUTO] open your eyes, relax\n"); buzz(BZ_RELAX); }
  }
  if (t < 12000) return;
  say("[AUTO] open your eyes, relax\n");
  if ((sqRn < 300 || sqN < 770) && sqTry < 2) {     // less than 60 % clean signal: once more
    ++sqTry;
    say("[AUTO] the signal was cut too often - the eye step once more\n");
    squeezeBegin();
    return;
  }
  if (sqN < 385) sqN = 0;                          // under 30 % clean even now: do not guess, unlock by bite instead
  squeezeFinish();
}

// =============================================================================
// 17. SAMPLE TICK (256 times per second)
// =============================================================================
static float readAdc(uint8_t pin, bool &clipped) { // clipped = at least 2 of the 4 readings are at the end of the ADC range
  uint32_t s = 0;
  uint8_t c = 0;
  for (uint8_t i = 0; i < ADC_OVERSAMPLE; ++i) {
    const uint32_t v = (uint32_t)analogRead(pin);
    s += v;
    if ((float)v <= RAIL_LOW || (float)v >= RAIL_HIGH) ++c;
  }
  clipped = c >= 2;
  return (float)s / (float)ADC_OVERSAMPLE;
}
// Electrode off = the signal sits at the end of the range, or keeps hitting it (a loose wire picks up mains hum).
// Every clipped sample counts 8, every clean one takes 1 off: 1/8 s stuck, or 0.3 s of strong hum, trips it.
static bool railStep(bool clip, uint16_t &score, uint16_t &cleanRun, bool &off) {      // true = just changed
  if (clip) { score = (uint16_t)(score < 500 ? score + 8 : 500); cleanRun = 0; }
  else { if (score > 0) --score; if (cleanRun < 60000) ++cleanRun; }
  if (!off && score >= 256) { off = true; return true; }
  if (off && cleanRun >= 128) { off = false; score = 0; return true; }
  return false;
}
static void padOff(const char *which) {             // an electrode that driving needs came off: stop at once, and lock
  say("[WARN] %s electrode loose or off - STOP\n", which);
  if (calPhase != CAL_OFF) return;
  stopAll();
  if (lockState != LOCK_LOCKED) lockNow("electrode off");
}
static void railCheck(bool clipH, bool clipV) {
  onRail = clipV;
  if (clipV) longer(eyeDeafUntilMs, 600);
  // A strong bite may touch the end of the range for a sample or two; a pulled cable stays there longer.
  static uint8_t runV = 0, runH = 0;
  runV = clipV ? (uint8_t)(runV < 200 ? runV + 1 : 200) : (uint8_t)0;
  runH = clipH ? (uint8_t)(runH < 200 ? runH + 1 : 200) : (uint8_t)0;
  if (runV >= CLIP_RUN) clipVMs = nowMs();
  if (runH >= CLIP_RUN) clipHMs = nowMs();
  if (railStep(clipV, satRunV, clrRunV, satV)) {
    if (satV) padOff("FOREHEAD");
    else { chV.reset(); eyeReset(); levelBase = 0.0f; deafFor(2000); say("[INFO] forehead electrode is back\n"); }
  }
  if (railStep(clipH, satRunH, clrRunH, satH)) {
    if (satH && padFault()) padOff("TEMPLE");
    else if (satH) say("[WARN] TEMPLE electrode loose or off (not needed right now)\n");
    else {                                          // back: old filter tails must not look like a bite
      chH.reset();
      if (me.jawSrc != SRC_FOREHEAD || calPhase != CAL_OFF) deafFor(800);
      say("[INFO] temple electrode is back\n");
    }
  }
}
static void onTick() {
  bool clipH = false, clipV = false;
  const float rawH = readAdc(PIN_TEMPLES, clipH), rawV = readAdc(PIN_FOREHEAD, clipV);
  ++sampleIndex;
  // R<sample number>,<forehead x4>,<temples x4>: a gap in the numbers = lines the serial port lost
  if (recording) {
    if (txCount + 640 < sizeof(txq)) say("R%u,%d,%d\n", (unsigned)(sampleIndex & 4095u), (int)lroundf(rawV * ADC_OVERSAMPLE), (int)lroundf(rawH * ADC_OVERSAMPLE));
    else ++txLost;                                  // room is kept for messages, so the loss itself is always reported
  }
  if (sysMode == MODE_BOOT) {
    if (++modeCount >= BOOT_SAMPLES) { sysMode = MODE_OFFSET; modeCount = 0; say("[START] measuring - sit still ...\n"); }
    return;
  }
  if (sysMode == MODE_OFFSET) {
    sumH += rawH; sumV += rawV; sum2H += (double)rawH * rawH; sum2V += (double)rawV * rawV;
    if (++modeCount < CAL_SAMPLES) return;
    chH.offset = (float)(sumH / modeCount);
    chV.offset = (float)(sumV / modeCount);
    chH.reset();
    chV.reset();
    say("[START] forehead level %.0f (moves %.0f), temple level %.0f (moves %.0f)\n", (double)chV.offset, sqrt(fmax(0.0, sum2V / modeCount - (double)chV.offset * chV.offset)),
        (double)chH.offset, sqrt(fmax(0.0, sum2H / modeCount - (double)chH.offset * chH.offset)));
    const double flatV = sum2V / modeCount - (double)chV.offset * chV.offset, flatH = sum2H / modeCount - (double)chH.offset * chH.offset;
    if (flatV < 1.0) say("[WARN] forehead pill: the signal is completely flat - check its power and OUT wire\n");
    if (flatH < 1.0) say("[WARN] temple pill: the signal is completely flat - check its power and OUT wire\n");
    if (chV.offset < 100 || chV.offset > 3995) say("[WARN] forehead pill: no signal - check its wiring and electrodes\n");
    if (chH.offset < 100 || chH.offset > 3995) say("[WARN] temple pill: no signal - check its wiring and electrodes\n");
    sysMode = MODE_WARMUP;
    modeCount = 0;
    return;
  }
  sideCheck();
  chH.process(rawH);
  chV.process(rawV);
  railCheck(clipH, clipV);
  if (sysMode == MODE_WARMUP) {
    if (++modeCount < WARM_SAMPLES) return;
    sysMode = MODE_RUN;
    readyMs = nowMs();
    eyeReset();
    levelBase = chV.level;
    say("[START] signals are running\n");
    if (!calWait) lockNow("start");
    return;
  }
  if (padFault() || before(deafUntilMs)) { biteIn = false; biteOnCnt = 0; eyeSkip(); }
  else {
    jawSample(jawNow());
    if (before(eyeDeafUntilMs)) eyeSkip(); else eyeSample(chV.eye);
  }
  noiseSample();
  lockSample(chV.emg, chH.emg);
  calSample();
  squeezeSample();
  commandService();
  if (plotter && (sampleIndex & 1u) == 0) say("%d,%d,%d,%d\n", (int)chV.eye, (int)jawNow(), (int)jawOnLevel(), moving ? 300 : 0);
}

// =============================================================================
// 18. KEYS, BOOT BUTTON, STATUS
// =============================================================================
static void help() {
  say("\n===== NeuroX Car Sender v14.4 (ESP32-S3 + 2 BioAmp pills) =====\n");
  say(" 1 clench = FORWARD | 2 clenches = RIGHT | 1 firm blink = REVERSE | 2 firm blinks = LEFT\n");
  say(" unlock: close your eyes firmly for 3 s | 3 s without a command = locked\n");
  say(" keys: a calibrate | k skip calibration | o lock/unlock | f b l r test the car | s stop\n");
  say("       [ ] turn time (%lu ms) | + - blink harder/softer | j J clench softer/harder | 0 both normal | p plotter | x record | h help\n", (unsigned long)turnMs);
  say(" BOOT button: short = STOP + LOCK (during calibration: skip it), hold 1.5 s = calibrate again\n\n");
}
static void testMove(Move m) {
  if (sysMode != MODE_RUN) return;
  say(moveStart(m) ? "[TEST] %s sent to the car\n" : "[TEST] %s: wait until the last move is over\n", moveName(m));
}
static void saveGain(const char *key, float g) {
  if (prefs.begin("neurox14", false)) { prefs.putUInt(key, (uint32_t)lroundf(g * 100.0f)); prefs.end(); }
}
static void setTurn(uint32_t ms) {
  turnMs = ms < 100 ? 100 : ms > 1000 ? 1000 : ms;
  if (prefs.begin("neurox14", false)) { prefs.putUInt("turn", turnMs); prefs.end(); }
  say("[SET] turn time %lu ms (saved)\n", (unsigned long)turnMs);
}
static void onKey(char c) {
  switch (c) {
    case 'a': case 'A': case 't': calStart("key"); break;
    case 'k': case 'K': calCancel(); break;
    case 'o': case 'O': if (calPhase == CAL_OFF && sysMode == MODE_RUN) { if (lockState == LOCK_LOCKED) lockOpen("o key", 0); else lockNow("o key"); } break;
    case 'f': case 'F': testMove(MV_FORWARD); break;
    case 'b': case 'B': testMove(MV_REVERSE); break;
    case 'l': case 'L': testMove(MV_LEFT); break;
    case 'r': case 'R': testMove(MV_RIGHT); break;
    case 's': case 'S': stopAll(); say("[STOP]\n"); break;
    case '[': setTurn(turnMs - 50); break;
    case ']': setTurn(turnMs + 50); break;
    case '+': case '=': blinkGain = fminf(blinkGain + 0.05f, 1.5f); saveGain("bgain", blinkGain); say("[SET] blink level x%.2f (blink harder), saved\n", (double)blinkGain); break;
    case '-': blinkGain = fmaxf(blinkGain - 0.05f, 0.5f); saveGain("bgain", blinkGain); say("[SET] blink level x%.2f (softer blinks count), saved\n", (double)blinkGain); break;
    case 'j': jawGain = fmaxf(jawGain - 0.1f, 0.5f); saveGain("jgain", jawGain); say("[SET] clench level x%.1f (softer clenches count), saved\n", (double)jawGain); break;
    case 'J': jawGain = fminf(jawGain + 0.1f, 2.0f); saveGain("jgain", jawGain); say("[SET] clench level x%.1f (clench harder), saved\n", (double)jawGain); break;
    case '0':
      blinkGain = jawGain = 1.0f;
      saveGain("bgain", 1.0f);
      saveGain("jgain", 1.0f);
      say("[SET] blink and clench levels back to normal, saved\n");
      break;
    case 'p': case 'P': plotter = !plotter; break;
    case 'x': case 'X':                             // raw signal for the simulator: 256 lines per second
      recording = !recording;
      plotter = false;
      say(recording ? "[REC] recording the raw signal - press x again to stop, then copy everything\n" : "[REC] stopped\n");
      break;
    case 'h': case 'H': case '?': help(); break;
    default: break;
  }
}
static void bootButton() {
  static bool down = false, done = false;
  static uint32_t t0 = 0;
  const bool p = digitalRead(PIN_BOOT) == LOW;
  if (p && !down) { down = true; done = false; t0 = nowMs(); }
  if (p && down && !done && since(t0) >= 1500) { done = true; calStart("BOOT button"); }
  if (!p && down) {
    down = false;
    if (done || since(t0) < 40 || sysMode != MODE_RUN) return;
    if (calPhase != CAL_OFF || calWait) {           // calibrating: skip it (after a battery swap, say)
      if (calibrated || calSaved) calCancel();
      else say("[AUTO] no saved calibration yet - please do this one\n");
    } else { stopAll(); lockNow("BOOT button"); }
  }
}
static void status() {
  if (since(statusMs) < 1000) return;
  statusMs = nowMs();
  refresh(deafUntilMs);
  refresh(eyeDeafUntilMs);
  refresh(graceMs);
  refresh(lightCueUntilMs);
  refresh(bzQuietMs);
  if (jawHotEver && since(jawHotMs) > 5000) jawHotEver = false;
  if (!before(blinkMuteUntilMs) && since(blinkMuteUntilMs) > 5000) blinkMuteUntilMs = nowMs() - 5000;
  if (txLost > 0) {
    const uint32_t n = txLost;
    txLost = 0;
    say("[WARN] the serial port was too slow: %lu lines lost\n", (unsigned long)n);
  }
  if (plotter || recording || sysMode != MODE_RUN) return;
  // 'sent' only means the radio accepted it. What really arrives is counted by the car and reported back.
  char car[32];
  if (carConnected()) snprintf(car, sizeof(car), "car OK, %u %% lost", (unsigned)carLoss);
  else snprintf(car, sizeof(car), "%s", carEver ? "CAR LOST" : "no car heard");
  static const char *const ls[] = {"LOCKED", "UNLOCKING", "ACTIVE"};
  say("[STAT] %-9s eye %+4.0f jaw %3.0f/%.0f forehead %3.0f temples %3.0f | F%lu R%lu <%lu >%lu soft%lu talk%lu | radio '%c' sent%lu fail%lu late%lu | %s%s%s\n",
      calPhase != CAL_OFF ? "CALIBRATE" : ls[lockState], (double)chV.eye, (double)jawNow(), (double)jawOnLevel(), (double)chV.emg, (double)chH.emg,
      (unsigned long)cntF, (unsigned long)cntR, (unsigned long)cntL, (unsigned long)cntT, (unsigned long)cntSoft, (unsigned long)cntTalk, radioCmd,
      (unsigned long)radioSent, (unsigned long)radioFail, (unsigned long)overruns, car, satV ? " FOREHEAD-OFF" : "", satH ? " TEMPLES-OFF" : "");
}
static void lightService() {
  Light l;
  if (before(lightCueUntilMs)) l = lightCue;
  else if (sysMode != MODE_RUN || calPhase != CAL_OFF || calWait) l = L_WAIT;
  else if (moving) l = L_MOVE;
  else if (lockState == LOCK_ACTIVE) l = readyShown ? L_ACTIVE : L_HOLD;
  else if (lockState == LOCK_RELEASE || holdTicked) l = L_HOLD;
  else l = L_LOCKED;
  if (sysMode == MODE_RUN && calPhase == CAL_OFF && !calWait && !carConnected() && (nowMs() % 1000UL) < 400) l = L_OFF;   // blinking = no car
  lightSet(l);
}

// =============================================================================
// 19. ARDUINO
// =============================================================================
void setup() {
  clockMs = (uint32_t)millis();
  Serial.begin(115200);
  pinMode(PIN_BOOT, INPUT_PULLUP);
  analogReadResolution(12);
  (void)analogRead(PIN_TEMPLES);                    // core 3.x: the pin must be an ADC pin before its range is set
  (void)analogRead(PIN_FOREHEAD);
  analogSetPinAttenuation(PIN_TEMPLES, ADC_11db);
  analogSetPinAttenuation(PIN_FOREHEAD, ADC_11db);
  chH.design();
  chV.design();
  chH.offset = chV.offset = 2048.0f;
  factoryProfile();
  calibrated = profileSaved = calLoad();
  help();
  const esp_reset_reason_t rr = esp_reset_reason();
  if (rr == ESP_RST_BROWNOUT) say("[WARN] the supply voltage dropped (brownout) - use a stronger power bank or cable\n");
  radioInit();
  radioSend('S');
  buzzInit();
  lightWrite(0, 0, 0);
  // Normal power-on: calibrate. After a crash / brownout: keep going with the saved calibration.
  const bool crashed = rr == ESP_RST_BROWNOUT || rr == ESP_RST_PANIC || rr == ESP_RST_INT_WDT || rr == ESP_RST_TASK_WDT || rr == ESP_RST_WDT;
  calWait = !(crashed && calibrated);
  nextTickUs = (uint32_t)micros() + TICK_BASE_US;
  statusMs = nowMs();
}
void loop() {
  clockMs = (uint32_t)millis();
  const uint32_t us = (uint32_t)micros();
  const int32_t late = (int32_t)(us - nextTickUs);
  if (late >= 0) {
    if ((uint32_t)late > RESYNC_LATE_US) { ++overruns; nextTickUs = us; tickFrac = 0; }
    onTick();
    tickFrac += TICK_FRAC_NUM;
    nextTickUs += TICK_BASE_US;
    if (tickFrac >= FS_HZ) { tickFrac -= FS_HZ; ++nextTickUs; }
    radioService();
    lightService();
  }
  for (uint8_t i = 0; i < 8 && Serial.available() > 0; ++i) onKey((char)Serial.read());
  bootButton();
  moveService();
  lockService();
  buzzService();
  status();
  txService();
}
