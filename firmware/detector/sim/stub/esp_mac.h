#pragma once
// 0.0.33b: sim stand-in
#include <stdint.h>
#define ESP_OK 0
#define ESP_MAC_BT 2
inline int esp_read_mac(uint8_t* m, int) { for (int i = 0; i < 6; i++) m[i] = (uint8_t)(0x10 + i); return ESP_OK; }
