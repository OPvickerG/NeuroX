// Whole chain: radio packets made by the real sender firmware (simulator, PKT_OUT) -> lossy air -> the real car receiver -> wheels.
// usage: chain <packets.txt> <loss 0..1>   prints one line per wheel movement: time, move, length
#include "Arduino.h"
#include "WiFi.h"
#include "esp_now.h"
#include <cstdlib>
#include <vector>
uint32_t g_ms = 0; int g_dig[64]; uint32_t g_duty[64]; bool g_attached[64]; HWSerial Serial; WiFiClass WiFi; EspClass ESP; esp_now_recv_cb_t g_recv = nullptr;
void (*g_onPin)() = nullptr; void (*g_onSend)(const uint8_t *, int) = nullptr;
#include "../NeuroX_Car_Receiver.ino"
int main(int c, char **v) {
  struct P { unsigned long long us; char cmd; unsigned seq; }; std::vector<P> p; FILE *f = fopen(v[1], "r"); P q;
  while (fscanf(f, "%llu %c %u", &q.us, &q.cmd, &q.seq) == 3) p.push_back(q);
  fclose(f); const double loss = atof(v[2]); uint8_t mac[6] = {1, 2, 3, 4, 5, 6}; Serial.quiet = true; setup(); size_t i = 0; char prev = 'S'; uint32_t t0 = 0;
  while (i < p.size() || prev != 'S') {
    while (i < p.size() && p[i].us / 1000 <= g_ms) { if (rand() / (double)RAND_MAX >= loss) { uint8_t d[6] = {'N', 'X', (uint8_t)p[i].cmd, (uint8_t)p[i].seq, 'C', (uint8_t)(0x5A ^ p[i].cmd ^ p[i].seq ^ 'C')}; esp_now_recv_info_t in = {mac}; g_recv(&in, d, 6); } ++i; }
    loop(); const int l = g_dig[19] - g_dig[18], r = g_dig[5] - g_dig[21]; const char s = l == 1 && r == 1 ? 'F' : l == -1 && r == -1 ? 'R' : l == -1 && r == 1 ? '<' : l == 1 && r == -1 ? '>' : 'S';
    if (s != prev) { if (prev != 'S') printf("%.3f %c %u\n", t0 / 1000.0, prev, g_ms - t0); t0 = g_ms; prev = s; } } }
