// S3 sketch + car sketch in one program, radio both ways. Build: ./pair.sh   Environment:
//   LOSS=0..1 lost packets (both ways) | CAROFF=a-b[,c-d] car switched off | S3OFF=a-b nothing arrives from the S3 | BOX=S..F wheelchair box on the air (its command) | BOXF=a-b box says F
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <random>
#include <vector>
#include "esp_now.h"
#include "Arduino.h"
extern void (*g_air)(const uint8_t *, int, double); extern void (*g_tick)(double);
void carSetup(void (*)(const uint8_t *, int), bool); void carLoop(uint32_t); void carRx(uint8_t *, const uint8_t *, int, uint32_t); char carState();
struct Pk { double t; uint8_t d[6]; int n; };
static std::deque<Pk> toCar, toS3; static std::mt19937 rg(12345); static double LOSS = 0; static double nowT = 0;
static std::vector<std::pair<double, double>> span(const char *k) { std::vector<std::pair<double, double>> v; const char *s = getenv(k); double a, b; int n; while (s && sscanf(s, "%lf-%lf%n", &a, &b, &n) == 2) { v.push_back({a, b}); s += n; if (*s == ',') ++s; else break; } return v; }
static bool in(const std::vector<std::pair<double, double>> &v, double t) { for (auto &p : v) if (t >= p.first && t < p.second) return true; return false; }
static std::vector<std::pair<double, double>> carOff, s3Off, boxF; static bool box = false;
static bool lost() { return std::uniform_real_distribution<double>(0, 1)(rg) < LOSS; }
static void air(const uint8_t *d, int n, double t) { if (in(s3Off, t) || lost()) return; Pk p; p.t = t + 0.001; p.n = n; memcpy(p.d, d, n); toCar.push_back(p); }
static void carTx(const uint8_t *d, int n) { if (lost()) return; Pk p; p.t = nowT + 0.001; p.n = n; memcpy(p.d, d, n); toS3.push_back(p); }
static uint8_t S3[6] = {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5}, CAR[6] = {0xC0, 1, 2, 3, 4, 5}, BOX[6] = {0xB0, 1, 2, 3, 4, 5};
static void tick(double t) {
  static double nextCar = 0, nextBox = 0; static char prev = 'S'; static double t0 = 0; static uint8_t bs = 0; static bool begun = false;
  if (!begun) { begun = true; carSetup(carTx, true); }
  nowT = t; const bool on = !in(carOff, t);
  while (!toCar.empty() && toCar.front().t <= t) { if (on) carRx(S3, toCar.front().d, toCar.front().n, (uint32_t)(t * 1000)); toCar.pop_front(); }
  if (box && t >= nextBox) { nextBox = t + 0.08; const uint8_t d[4] = {'N', 'X', (uint8_t)(in(boxF, t) ? 'F' : 'S'), bs++}; if (on && !lost()) carRx(BOX, d, 4, (uint32_t)(t * 1000)); }
  if (on && t >= nextCar) { nextCar = t + 0.002; carLoop((uint32_t)(t * 1000)); }
  while (!toS3.empty() && toS3.front().t <= t) { if (g_rxcb) g_rxcb(CAR, toS3.front().d, toS3.front().n); toS3.pop_front(); }
  const char s = on ? carState() : 'S'; if (s != prev) { if (prev != 'S') printf("%9.3f| WHEELS %c for %.0f ms\n", t0, prev, (t - t0) * 1000); t0 = t; prev = s; }
}
static void rgb(uint8_t r, uint8_t g, uint8_t b) { printf("%9.3f| LIGHT %d %d %d\n", nowT, r, g, b); }
static struct Init { Init() { LOSS = getenv("LOSS") ? atof(getenv("LOSS")) : 0; carOff = span("CAROFF"); s3Off = span("S3OFF"); boxF = span("BOXF"); box = getenv("BOX") != nullptr; g_air = air; g_tick = tick; if (getenv("RGB")) g_rgb = rgb; } } init;
