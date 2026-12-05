#pragma once
#include <Arduino.h>
typedef enum { WIFI_PKT_MGMT, WIFI_PKT_CTRL, WIFI_PKT_DATA, WIFI_PKT_MISC } wifi_promiscuous_pkt_type_t;
struct wifi_pkt_rx_ctrl_t { int rssi; int channel; int sig_len; };
typedef struct { wifi_pkt_rx_ctrl_t rx_ctrl; uint8_t payload[0]; } wifi_promiscuous_pkt_t;
typedef struct { uint32_t filter_mask; } wifi_promiscuous_filter_t;
#define WIFI_PROMIS_FILTER_MASK_MGMT 1
#define WIFI_PROMIS_FILTER_MASK_DATA 4
#define WIFI_SECOND_CHAN_NONE 0
inline void esp_wifi_set_promiscuous_filter(wifi_promiscuous_filter_t*){} inline void esp_wifi_set_promiscuous_rx_cb(void(*)(void*,wifi_promiscuous_pkt_type_t)){}
inline void esp_wifi_set_promiscuous(bool){} inline void esp_wifi_set_channel(int,int){}
