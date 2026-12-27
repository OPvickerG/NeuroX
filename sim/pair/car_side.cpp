// the real car sketch in its own name space, so it can run in one program with the real S3 sketch (see pair.cpp)
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cstdarg>
#include <string>
#include <deque>
#include <algorithm>
#include <initializer_list>
#include <map>
namespace car {
#include "Arduino.h"
#include "WiFi.h"
#include "esp_now.h"
uint32_t g_ms = 0; int g_dig[64]; uint32_t g_duty[64]; bool g_attached[64]; HWSerial Serial; WiFiClass WiFi; EspClass ESP; esp_now_recv_cb_t g_recv = nullptr;
void (*g_onPin)() = nullptr; void (*g_onSend)(const uint8_t *, int) = nullptr;
#include CAR_SKETCH
}
void carSetup(void (*tx)(const uint8_t *, int), bool quiet) { car::Serial.quiet = quiet; car::g_onSend = tx; car::setup(); }
void carLoop(uint32_t ms) { car::g_ms = ms; car::loop(); }
void carRx(uint8_t *mac, const uint8_t *d, int n, uint32_t ms) { car::g_ms = ms; car::esp_now_recv_info_t i = {mac}; car::g_recv(&i, d, n); }
char carState() { const int l = car::g_dig[19] - car::g_dig[18], r = car::g_dig[5] - car::g_dig[21]; return l == 1 && r == 1 ? 'F' : l == -1 && r == -1 ? 'R' : l == -1 && r == 1 ? '<' : l == 1 && r == -1 ? '>' : 'S'; }
