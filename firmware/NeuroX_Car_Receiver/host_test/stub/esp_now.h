#pragma once
#include <cstdint>
#define ESP_OK 0
struct esp_now_recv_info_t { uint8_t *src_addr; };
typedef void (*esp_now_recv_cb_t)(const esp_now_recv_info_t *, const uint8_t *, int);
extern esp_now_recv_cb_t g_recv;
inline int esp_now_init() { return ESP_OK; }
inline int esp_now_register_recv_cb(esp_now_recv_cb_t cb) { g_recv = cb; return ESP_OK; }
typedef struct { uint8_t peer_addr[6]; uint8_t channel; int ifidx; bool encrypt; } esp_now_peer_info_t;
#define WIFI_IF_STA 0
inline int esp_now_add_peer(const esp_now_peer_info_t *) { return ESP_OK; }
extern void (*g_onSend)(const uint8_t *, int);
inline int esp_now_send(const uint8_t *, const uint8_t *d, size_t n) { if (g_onSend) g_onSend(d, (int)n); return ESP_OK; }
