/*
 * =============================================================================
 *  NeuroX_Car_Receiver.ino  -  v14.2  -  ESP32 Dev Module + L298N on the car
 *  Listens to NeuroX_Car_Sender.ino over ESP-NOW and drives the two motor sides.
 *  It listens ONLY to that sender. The wheelchair box and the older NeuroX_Final_Sender are ignored,
 *  so the car never drives along with the wheelchair (OLD_SENDERS = true below brings them back).
 *  Twice a second it answers the sender: "I hear you, x % of the packets are lost".
 *
 *  WIRING (same as before)
 *    GPIO 19 -> IN1, GPIO 18 -> IN2   left motors
 *    GPIO  5 -> IN3, GPIO 21 -> IN4   right motors
 *    ENA + ENB jumpers ON (full speed)
 *    L298N GND -> ESP32 GND and battery minus (all grounds together)
 *    L298N 5V -> ESP32 VIN  (5V-EN jumper ON, battery 7 - 12 V)
 *
 *  LIGHT on the board (GPIO 2): slow blink = waiting for the sender,
 *  on = connected, fast blink = moving.
 *
 *  SAFETY
 *    - no packet for 0.5 s            -> STOP
 *    - one move longer than 1.5 s     -> STOP until the sender says S (stuck sender)
 *    - after power-on or a lost link  -> moves only after an S was heard first
 *    - changing direction             -> brakes 0.15 s first (protects motors and battery)
 *    - listens to ONE sender: the first one it hears. Another car sender
 *      is ignored until yours has been silent for 5 s.
 *
 *  WRONG DIRECTION? Type in the Serial Monitor (115200):
 *    1 = left motors run backwards -> flip   2 = right motors -> flip   3 = swap left / right
 *    f b l r = test one move, s = stop. The settings are saved on the board.
 *
 *  Arduino IDE: board "ESP32 Dev Module", core 2.0.x or 3.x, no extra library.
 * =============================================================================
 */
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_system.h>
#include <Preferences.h>
#include <string.h>
#if __has_include(<esp_arduino_version.h>)
#include <esp_arduino_version.h>
#endif

static const bool     OLD_SENDERS = false;          // true = also listen to the older senders (NeuroX_Final_Sender, wheelchair box)
static const uint8_t  PIN_L1 = 19, PIN_L2 = 18;     // left motors  (IN1, IN2)
static const uint8_t  PIN_R1 = 5,  PIN_R2 = 21;     // right motors (IN3, IN4)
static const uint8_t  PIN_LED = 2;
static const uint8_t  ESPNOW_CHANNEL = 1;           // same as the sender (crowded Wi-Fi? use 6 or 11 in BOTH sketches)
static const uint32_t FAILSAFE_MS    = 500;
static const uint32_t MAX_MOVE_MS    = 1500;
static const uint32_t BRAKE_MS       = 150;
static const uint32_t OWNER_MS       = 5000;
static const uint32_t STATUS_MS      = 2000;
static const uint32_t HINT_MS        = 10000;
static const uint32_t ANSWER_MS      = 500;
static const uint8_t  BROADCAST_MAC[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

struct __attribute__((packed)) CarPacket { uint8_t magic0, magic1, cmd, seq, device, check; };   // older senders: only the first 4
struct __attribute__((packed)) CarAnswer { uint8_t magic0, magic1, lossPct, cmd, tag0, tag1; };

// written by the radio task, read by loop(): always under the lock
static portMUX_TYPE rxLock = portMUX_INITIALIZER_UNLOCKED;
static char     rxCmd = 'S';
static uint32_t rxMs = 0, rxGood = 0, rxBad = 0, rxLost = 0, rxOther = 0, rxOld = 0;
static bool     rxEver = false, rxStopSeen = false;
static bool     ownerNew = false;                   // the sender we listen to is a car sender (6-byte packets)
static uint8_t  ownerCount = 0;                     // goes up every time another sender takes over
static uint8_t  rxSeq = 0;
static uint8_t  owner[6] = {0, 0, 0, 0, 0, 0};

static Preferences prefs;
static bool flipL = false, flipR = false, swapLR = false;
static char nowCmd = 'S', lastDir = 'S';
static uint32_t moveMs = 0, dirEndMs = 0, statusMs = 0, ledMs = 0, testUntilMs = 0, answerMs = 0, ansGood = 0, ansLost = 0, hintMs = 0, oldSeen = 0;
static uint8_t ownerSeen = 0;
static bool canAnswer = false;
static bool armed = false, stuck = false, linkUp = false, ledOn = false;
static char testCmd = 'S';

static bool isDir(char c) { return c == 'F' || c == 'R' || c == '<' || c == '>'; }

// ---------------------------------------------------------------- motors
static void side(bool left, int dir) {              // dir: 1 forward, -1 backward, 0 brake
  const bool useLeftPins = (left != swapLR);
  if (left ? flipL : flipR) dir = -dir;
  const uint8_t a = useLeftPins ? PIN_L1 : PIN_R1, b = useLeftPins ? PIN_L2 : PIN_R2;
  if (dir <= 0) digitalWrite(a, LOW);               // never both HIGH, not even for a moment
  if (dir >= 0) digitalWrite(b, LOW);
  if (dir > 0) digitalWrite(a, HIGH);
  if (dir < 0) digitalWrite(b, HIGH);
}
static const char *cmdName(char c) {
  return c == 'F' ? "FORWARD" : c == 'R' ? "REVERSE" : c == '<' ? "TURN LEFT" : c == '>' ? "TURN RIGHT" : "STOP";
}
static void motors(char c, uint32_t now) {
  if (isDir(nowCmd) && c != nowCmd) { lastDir = nowCmd; dirEndMs = now; }
  const int l = (c == 'F' || c == '>') ? 1 : (c == 'R' || c == '<') ? -1 : 0;
  const int r = (c == 'F' || c == '<') ? 1 : (c == 'R' || c == '>') ? -1 : 0;
  side(true, l);
  side(false, r);
  if (isDir(c)) moveMs = now;
  if (c != nowCmd) Serial.printf("[MOVE] %s\n", cmdName(c));
  nowCmd = c;
}
static void drive(char want, uint32_t now) {
  if (want == nowCmd) return;
  if (!isDir(want)) { motors('S', now); return; }
  if (isDir(nowCmd)) { motors('S', now); return; }                                  // another move is running: brake first
  if (isDir(lastDir) && lastDir != want && (uint32_t)(now - dirEndMs) < BRAKE_MS) return;
  motors(want, now);
}

// ---------------------------------------------------------------- radio (runs in the Wi-Fi task: short)
static void onPacket(const uint8_t *mac, const uint8_t *data, int len) {
  const uint32_t now = (uint32_t)millis();
  CarPacket p = {0, 0, 0, 0, 0, 0};
  const bool newer = len == (int)sizeof(p), older = len == 4;
  if (newer || older) memcpy(&p, data, (size_t)len);
  bool ok = (newer || older) && p.magic0 == 'N' && p.magic1 == 'X' && (isDir((char)p.cmd) || p.cmd == 'S');
  if (newer) ok = ok && p.device == 'C' && p.check == (uint8_t)(0x5A ^ p.cmd ^ p.seq ^ 'C');
  portENTER_CRITICAL(&rxLock);
  const bool same = rxEver && memcmp(owner, mac, 6) == 0;
  const bool busy = rxEver && (uint32_t)(now - rxMs) < OWNER_MS && !(newer && !ownerNew);    // a car sender never has to wait for an older one
  if (!ok) rxBad = rxBad + 1;
  else if (older && !OLD_SENDERS) rxOld = rxOld + 1;
  else if (!same && busy) rxOther = rxOther + 1;
  else {
    if (!same) { memcpy(owner, mac, 6); rxSeq = (uint8_t)(p.seq - 1); rxStopSeen = false; ownerCount = (uint8_t)(ownerCount + 1); }
    ownerNew = newer;
    const uint8_t gap = (uint8_t)(p.seq - rxSeq - 1);
    if (gap < 50) rxLost = rxLost + gap;
    rxSeq = p.seq;
    rxCmd = (char)p.cmd;
    if (p.cmd == 'S') rxStopSeen = true;
    rxMs = now;
    rxEver = true;
    rxGood = rxGood + 1;
  }
  portEXIT_CRITICAL(&rxLock);
}
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
static void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) { onPacket(info->src_addr, data, len); }
#else
static void onRecv(const uint8_t *mac, const uint8_t *data, int len) { onPacket(mac, data, len); }
#endif

// ---------------------------------------------------------------- settings + bench test
static void saveSet() {
  if (prefs.begin("nxcar", false)) { prefs.putUInt("set", (flipL ? 1u : 0u) | (flipR ? 2u : 0u) | (swapLR ? 4u : 0u)); prefs.end(); }
  Serial.printf("[SET] left flipped: %s | right flipped: %s | sides swapped: %s (saved)\n", flipL ? "yes" : "no", flipR ? "yes" : "no", swapLR ? "yes" : "no");
}
static void onKey(char c) {
  const uint32_t now = (uint32_t)millis();
  if (c == '1') { motors('S', now); flipL = !flipL; saveSet(); }
  if (c == '2') { motors('S', now); flipR = !flipR; saveSet(); }
  if (c == '3') { motors('S', now); swapLR = !swapLR; saveSet(); }
  char t = 0;
  if (c == 'f' || c == 'F') t = 'F';
  if (c == 'b' || c == 'B') t = 'R';
  if (c == 'l' || c == 'L') t = '<';
  if (c == 'r' || c == 'R') t = '>';
  if (c == 's' || c == 'S') { testUntilMs = 0; testCmd = 'S'; motors('S', now); }
  if (t && linkUp) Serial.println("[TEST] switch the sender off first");
  else if (t) { testCmd = t; testUntilMs = now + 600; Serial.printf("[TEST] %s\n", cmdName(t)); }
}

// ----------------------------------------------------------------
void setup() {
  const uint8_t pins[4] = {PIN_L1, PIN_L2, PIN_R1, PIN_R2};
  for (uint8_t i = 0; i < 4; ++i) { digitalWrite(pins[i], LOW); pinMode(pins[i], OUTPUT); digitalWrite(pins[i], LOW); }
  pinMode(PIN_LED, OUTPUT);
  Serial.begin(115200);
  delay(200);
  Serial.println("\n===== NeuroX Car Receiver v14.2 (ESP32 + L298N) =====");
  if (esp_reset_reason() == ESP_RST_BROWNOUT)
    Serial.println("[WARN] the battery voltage dropped too far when the motors started (brownout) - charge it or use a stronger one");
  if (prefs.begin("nxcar", false)) {
    const uint32_t v = prefs.getUInt("set", 0);
    prefs.end();
    flipL = v & 1u; flipR = v & 2u; swapLR = v & 4u;
  }
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_ps(WIFI_PS_NONE);
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
  if (esp_now_init() != ESP_OK) {
    Serial.println("[ERROR] ESP-NOW did not start - restarting");
    delay(2000);
    ESP.restart();
  }
  esp_now_register_recv_cb(onRecv);
  esp_now_peer_info_t peer;
  memset(&peer, 0, sizeof(peer));
  memcpy(peer.peer_addr, BROADCAST_MAC, 6);
  peer.channel = ESPNOW_CHANNEL;
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;
  canAnswer = esp_now_add_peer(&peer) == ESP_OK;
  Serial.println("Keys: f b l r test a move | 1 flip left | 2 flip right | 3 swap sides | s stop");
  Serial.println("[LINK] waiting for the sender ...");
}

void loop() {
  portENTER_CRITICAL(&rxLock);
  const bool ever = rxEver, stopSeen = rxStopSeen;
  const uint32_t last = rxMs, good = rxGood, bad = rxBad, lost = rxLost, other = rxOther, old = rxOld;
  const char cmd = rxCmd;
  const uint8_t tag0 = owner[4], tag1 = owner[5], who = ownerCount;
  portEXIT_CRITICAL(&rxLock);
  const uint32_t now = (uint32_t)millis();          // read AFTER the copy, so 'last' is never in the future

  if (who != ownerSeen) { ownerSeen = who; armed = false; }     // another sender: it has to say S first, too
  const bool fresh = ever && (uint32_t)(now - last) <= FAILSAFE_MS;
  if (fresh != linkUp) {
    linkUp = fresh;
    if (fresh) Serial.println("[LINK] connected");
    else {
      Serial.println("[LINK] LOST -> STOP");
      armed = false;
      portENTER_CRITICAL(&rxLock);
      rxStopSeen = false;
      portEXIT_CRITICAL(&rxLock);
    }
  } else if (fresh && stopSeen) armed = true;

  char want = (fresh && armed) ? cmd : 'S';
  if (want == 'S') stuck = false;
  if (testUntilMs != 0) {                           // bench test keys: only while no sender is connected
    if (!fresh && (int32_t)(testUntilMs - now) > 0) want = testCmd;
    else testUntilMs = 0;
  }
  if (isDir(nowCmd) && want == nowCmd && (uint32_t)(now - moveMs) >= MAX_MOVE_MS && !stuck) {
    stuck = true;
    Serial.println("[SAFE] one move lasted too long -> STOP");
  }
  drive(stuck ? 'S' : want, now);

  if (canAnswer && fresh && (uint32_t)(now - answerMs) >= ANSWER_MS) {       // tell the sender what really arrives
    const uint32_t g = good - ansGood, l = lost - ansLost;
    answerMs = now;
    ansGood = good;
    ansLost = lost;
    const CarAnswer a = {'N', 'K', (uint8_t)(g + l ? 100 * l / (g + l) : 0), (uint8_t)nowCmd, tag0, tag1};
    esp_now_send(BROADCAST_MAC, (const uint8_t *)&a, sizeof(a));
  }

  const uint32_t half = !linkUp ? 500 : isDir(nowCmd) ? 60 : 0;
  if (half == 0) { if (!ledOn) { ledOn = true; digitalWrite(PIN_LED, HIGH); } }
  else if ((uint32_t)(now - ledMs) >= half) { ledMs = now; ledOn = !ledOn; digitalWrite(PIN_LED, ledOn ? HIGH : LOW); }

  if ((uint32_t)(now - statusMs) >= STATUS_MS) {
    statusMs = now;
    Serial.printf("[STAT] link %s | %s | packets %lu, lost %.1f %%, bad %lu, other sender %lu\n", linkUp ? "OK" : "none", cmdName(nowCmd),
                  (unsigned long)good, good + lost ? 100.0 * (double)lost / (double)(good + lost) : 0.0, (unsigned long)bad, (unsigned long)other);
    if (old != oldSeen && !linkUp && (uint32_t)(now - hintMs) >= HINT_MS) {
      hintMs = now;
      Serial.println("[LINK] I hear the wheelchair box or an older sender: ignored. To use it, set OLD_SENDERS = true at the top");
    }
    oldSeen = old;
  }
  while (Serial.available() > 0) onKey((char)Serial.read());
  delay(2);
}
