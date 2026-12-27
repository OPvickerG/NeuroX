// Runs the real car receiver on the PC with a fake ESP32 + radio.
#include "Arduino.h"
#include "WiFi.h"
#include "esp_now.h"
#include <cstdlib>
uint32_t g_ms = 0; int g_dig[64]; uint32_t g_duty[64]; bool g_attached[64]; HWSerial Serial; WiFiClass WiFi; EspClass ESP; esp_now_recv_cb_t g_recv = nullptr;
void (*g_onPin)() = nullptr; void (*g_onSend)(const uint8_t *, int) = nullptr;
#ifndef SKETCH
#define SKETCH "../NeuroX_Car_Receiver.ino"
#endif
#include SKETCH
static int fails = 0, checks = 0; static uint8_t sq = 0;
#define CHECK(c, ...) do { ++checks; if (!(c)) { ++fails; printf("  FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static uint8_t ME[6] = {1, 2, 3, 4, 5, 6}, OTHER[6] = {9, 9, 9, 9, 9, 9}, BOX[6] = {7, 7, 7, 7, 7, 7};
static bool legacy = false;     // true = 4-byte packets of the older senders
static void pkt(char c, uint8_t *mac = ME) { uint8_t d[6] = {'N', 'X', (uint8_t)c, sq, 'C', (uint8_t)(0x5A ^ c ^ sq ^ 'C')}; ++sq; esp_now_recv_info_t i = {mac}; g_recv(&i, d, legacy ? 4 : 6); }
static int answers = 0; static uint8_t lastAns[6]; static void onSend(const uint8_t *d, int n) { if (n == 6) { ++answers; memcpy(lastAns, d, 6); } }
static bool shoot = false; static uint32_t jumps = 0;
static int lw() { return g_dig[19] - g_dig[18]; }      // left wheel: +1 forward, -1 back
static int rw() { return g_dig[5] - g_dig[21]; }
static char state() { return lw() == 1 && rw() == 1 ? 'F' : lw() == -1 && rw() == -1 ? 'R' : lw() == -1 && rw() == 1 ? '<' : lw() == 1 && rw() == -1 ? '>' : lw() == 0 && rw() == 0 ? 'S' : '?'; }
static void pinHook() { if ((g_dig[19] && g_dig[18]) || (g_dig[5] && g_dig[21])) shoot = true; }
static uint32_t lastMoveEnd = 0; static char lastMove = 'S', prev = 'S'; static uint32_t minGap = 99999, longest = 0, started = 0;
static void step() { loop(); const char s = state(); if (s != prev) { if (prev != 'S') { lastMoveEnd = g_ms; lastMove = prev; longest = std::max(longest, g_ms - started); }
    if (s != 'S') { if (lastMove != 'S' && s != lastMove) minGap = std::min(minGap, g_ms - lastMoveEnd); if (prev != 'S') minGap = 0; started = g_ms; } prev = s; } }
static void run(uint32_t ms, char send = 0, uint32_t every = 80, double loss = 0, uint8_t *mac = ME) {
  const uint32_t t0 = g_ms; uint32_t nx = g_ms; while (g_ms - t0 < ms) { if (send && (int32_t)(g_ms - nx) >= 0) { nx += every; if (rand() / (double)RAND_MAX >= loss) pkt(send, mac); else ++sq; } step(); } }
static uint8_t bq = 0;
static void box(char c) { uint8_t d[4] = {'N', 'X', (uint8_t)c, bq}; ++bq; esp_now_recv_info_t i = {BOX}; g_recv(&i, d, 4); }      // wheelchair box: 4 bytes, no 'C'
// both repeat their command every 80 ms, 0 = switched off. Returns how long the car moved
static uint32_t both(uint32_t ms, char mine, char chair) { const uint32_t t0 = g_ms; uint32_t a = g_ms, b = g_ms + 40, moved = 0; while (g_ms - t0 < ms) { if (mine && (int32_t)(g_ms - a) >= 0) { a += 80; pkt(mine); } if (chair && (int32_t)(g_ms - b) >= 0) { b += 80; box(chair); } const uint32_t q = g_ms; step(); if (state() != 'S') moved += g_ms - q; } return moved; }
int main() {
  Serial.quiet = true; g_onPin = pinHook; g_onSend = onSend; setup();
  printf("1 power-on: motors off\n"); run(1000); CHECK(state() == 'S', "moving at boot");
  printf("2 sender already sending F when the car starts: does not move\n"); run(1000, 'F'); CHECK(state() == 'S', "moved before an S");
  printf("3 every command drives the right pins\n"); run(300, 'S');
  for (char c : {'F', 'R', '<', '>'}) { run(300, 'S'); run(300, c); CHECK(state() == c, "'%c' gave '%c'", c, state()); }
  printf("4 STOP is immediate\n"); run(300, 'S'); run(200, 'F'); pkt('S'); step(); step(); CHECK(state() == 'S', "still moving 4 ms after S");
  printf("5 sender off while driving: stops within 0.51 s\n"); run(300, 'S'); run(200, 'F'); CHECK(state() == 'F', "not driving"); { uint32_t t = g_ms; while (state() != 'S' && g_ms - t < 3000) step(); CHECK(g_ms - t <= 510, "took %u ms", g_ms - t); }
  printf("6 link back with F: waits for an S first\n"); run(400, 'F'); CHECK(state() == 'S', "moved at once"); run(200, 'S'); run(200, 'F'); CHECK(state() == 'F', "did not drive after S");
  printf("7 stuck sender (F forever): stops after 1.5 s and stays stopped until S\n"); run(300, 'S'); run(1400, 'F'); CHECK(state() == 'F', "stopped too early"); run(400, 'F'); CHECK(state() == 'S', "did not stop"); run(3000, 'F'); CHECK(state() == 'S', "moved again"); run(200, 'S'); run(200, 'F'); CHECK(state() == 'F', "did not recover");
  printf("8 direction change brakes at least 0.15 s\n"); minGap = 99999; run(200, 'S'); run(250, 'F'); run(400, 'R'); CHECK(state() == 'R', "no reverse"); run(400, '<'); run(400, '>'); CHECK(minGap >= BRAKE_MS && minGap < 200, "gap %u ms", minGap);
  printf("9 another NeuroX sender is ignored\n"); run(500, 'S'); { bool moved = false; for (int i = 0; i < 40; ++i) { pkt('S'); pkt('F', OTHER); for (int k = 0; k < 20; ++k) { step(); moved |= state() != 'S'; } } CHECK(!moved, "other sender moved the car"); }
  printf("10 own sender gone for 5 s: the other one may take over\n"); run(5200); run(300, 'S', 80, 0, OTHER); run(200, 'F', 80, 0, OTHER); CHECK(state() == 'F', "no take-over"); run(200, 'S', 80, 0, OTHER); run(5200); run(300, 'S'); run(200, 'F'); CHECK(state() == 'F', "own sender not back");
  printf("11 broken packets are ignored\n"); run(300, 'S'); { uint32_t b = rxBad; esp_now_recv_info_t i = {ME}; uint8_t a1[4] = {'N', 'X', 'Z', 0}, a2[3] = {'N', 'X', 'F'}, a3[4] = {'N', 'H', 'F', 0}, a4[8] = {'N', 'X', 'F', 0, 0, 0, 0, 0}; g_recv(&i, a1, 4); g_recv(&i, a2, 3); g_recv(&i, a3, 4); g_recv(&i, a4, 8); step(); CHECK(rxBad == b + 4 && state() == 'S', "bad packet accepted"); }
  printf("12 30 %% of all packets lost: 200 real drive pulses still arrive\n"); { int ok = 0; for (int n = 0; n < 200; ++n) { char c = "FR<>"[rand() % 4]; uint32_t len = (c == 'F' || c == 'R') ? 420 : 300; bool saw = false; uint32_t t0 = g_ms, nx = g_ms; int burst = 3;
      while (g_ms - t0 < len) { if (burst > 0 || (int32_t)(g_ms - nx) >= 0) { if (rand() % 100 >= 30) pkt(c); else ++sq; if (burst > 0) --burst; nx = g_ms + (g_ms - t0 < 250 ? 25 : 80); } step(); saw |= state() == c; }
      uint32_t t1 = g_ms; burst = 3; nx = g_ms; while (g_ms - t1 < 500) { if (burst > 0 || (int32_t)(g_ms - nx) >= 0) { if (rand() % 100 >= 30) pkt('S'); else ++sq; if (burst > 0) --burst; nx = g_ms + 25; } step(); } ok += saw && state() == 'S'; } CHECK(ok == 200, "only %d of 200", ok); }
  printf("13 one hour of random radio chaos: never both pins on, never faster than the brake, never a move over 1.5 s\n");
  minGap = 99999; longest = 0; prev = state(); for (uint32_t n = 0; n < 40000; ++n) { const char *C = "FR<>SSSSSSZ"; char c = C[rand() % 11]; run(rand() % 180, c, 20 + rand() % 120, 0.3, rand() % 9 ? ME : OTHER); if (rand() % 200 == 0) run(800); }
  CHECK(!shoot, "both pins of one motor were on"); CHECK(minGap >= BRAKE_MS, "direction change after only %u ms", minGap); CHECK(longest <= MAX_MOVE_MS + 10, "a move lasted %u ms", longest);
  printf("14 keys: test moves only without a sender, flips are saved\n"); run(5000); Serial.in.push_back('f'); run(100); CHECK(state() == 'F', "test key"); run(700); CHECK(state() == 'S', "test did not end");
  Serial.in.push_back('1'); run(20); Serial.in.push_back('f'); run(100); CHECK(state() == '<', "flip left: %c", state()); run(700); Serial.in.push_back('1'); Serial.in.push_back('3'); run(20); Serial.in.push_back('l'); run(100); CHECK(state() == '>', "swap sides: %c", state()); run(700);
  CHECK(Preferences::m()["set"] == 4, "not saved"); Serial.in.push_back('3'); run(20); run(300, 'S'); Serial.in.push_back('f'); run(100, 'S'); CHECK(state() == 'S', "test key worked while the sender is connected");
  printf("15 clock overflow after 49 days\n"); g_ms = 0xFFFFFF00u; portENTER_CRITICAL(&rxLock); rxMs = g_ms; portEXIT_CRITICAL(&rxLock); run(300, 'S'); run(300, 'F'); CHECK(state() == 'F', "no drive across the overflow"); run(700); CHECK(state() == 'S', "failsafe broken across the overflow");
  printf("16 answers the sender twice a second, with its address tag and the real loss\n"); run(1000, 'S'); answers = 0; run(5000, 'S', 80, 0.3); CHECK(answers >= 9 && answers <= 11, "%d answers in 5 s", answers); CHECK(lastAns[0] == 'N' && lastAns[1] == 'K' && lastAns[4] == ME[4] && lastAns[5] == ME[5], "wrong answer"); CHECK(lastAns[2] > 0 && lastAns[2] < 80, "loss %u %%", lastAns[2]); run(1500); answers = 0; run(3000); CHECK(answers == 0, "answers without a sender");
  printf("17 newer packets: wrong device or wrong check byte is refused, older 4-byte packets only with OLD_SENDERS\n"); run(300, 'S'); { uint32_t b = rxBad; esp_now_recv_info_t i = {ME}; uint8_t w[6] = {'N', 'X', 'F', sq, 'W', (uint8_t)(0x5A ^ 'F' ^ sq ^ 'W')}, z[6] = {'N', 'X', 'F', sq, 'C', 0}; g_recv(&i, w, 6); g_recv(&i, z, 6); step(); step(); CHECK(rxBad == b + 2 && state() == 'S', "accepted"); }
  legacy = true; run(300, 'S'); run(200, 'F'); CHECK(state() == (OLD_SENDERS ? 'F' : 'S'), "older sender: %c", state()); run(200, 'S'); legacy = false; run(200, 'S');
  printf("18 the wheelchair box is on the air too\n");
  run(6000); both(3000, 0, 'S'); both(1000, 'S', 'S'); { uint32_t m = both(400, 'F', 'S'); CHECK(m > 330 && state() == 'F', "box first, then the S3: moved %u ms", m); } both(500, 'S', 'S');
  both(10000, 0, 'S'); both(1000, 'S', 'S'); { uint32_t m = both(400, 'F', 'S'); CHECK(m > 330, "S3 back after 10 s: moved %u ms", m); } both(500, 'S', 'S');
  both(8000, 0, 'S'); { uint32_t m = both(1000, 0, 'F'); CHECK(OLD_SENDERS ? m > 800 : m == 0, "somebody drives the wheelchair: the car moved %u ms", m); } both(500, 0, 'S');
  both(8000, 0, 'S'); both(300, 0, 'F'); { uint32_t m = both(600, 'F', 'F'); CHECK(m < 20, "S3 takes over with F: moved %u ms before it said S", m); } both(300, 'S', 'F'); { uint32_t m = both(400, 'F', 'S'); CHECK(m > 330, "S3 in charge: moved %u ms", m); } both(500, 'S', 0);
  printf("\n%d checks, %d failed (OLD_SENDERS = %s)\n", checks, fails, OLD_SENDERS ? "true" : "false"); return fails != 0;
}
