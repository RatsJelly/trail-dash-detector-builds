#pragma once
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <cstdint>
#include <cctype>
#include <cstdarg>
#include <vector>
#include <string>
#include <deque>
#define ESP_ARDUINO_VERSION_MAJOR 3
#define IRAM_ATTR
#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define ADC_0db 0
#define VSPI 3
extern uint32_t simMs;
inline uint32_t millis() { return simMs; }
inline void delay(uint32_t) {}
inline void delayMicroseconds(uint32_t) {}
inline int digitalRead(int) { return 1; }
inline int simPin[64];   // fw 2.6: the last level written to each pin, for the LED checks
inline void digitalWrite(int p, int v) { if (p >= 0 && p < 64) simPin[p] = v; }
inline void pinMode(int, int) {}
inline int analogRead(int) { return 100; }
inline void analogSetAttenuation(int) {}
inline void ledcAttach(int, int, int) {}
inline void ledcWrite(int, uint32_t) {}
struct EspT { void restart() {} uint32_t getFreeHeap() { return 100000; } uint32_t getMinFreeHeap() { return 90000; } uint32_t getMaxAllocHeap() { return 60000; } }; inline EspT ESP;   // fw 2.20: restart after an update
struct SerialT { void begin(int){} int available(){return 0;} int read(){return -1;} void println(const char*){} void print(const char*){}
  void printf(const char*, ...){} };
extern SerialT Serial;
// fw 2.7: UART1 to the Meshtastic node. Tests push bytes into `in` and read how many were written.
#define SERIAL_8N1 0x800001c
struct HwSerialT { std::deque<uint8_t> in; size_t written = 0; std::string out; size_t rxBuf = 256;
  size_t setRxBufferSize(size_t n) { rxBuf = n; return n; }
  void begin(unsigned long, uint32_t, int, int) {} int available() { return (int)in.size(); }
  int read() { if (in.empty()) return -1; int b = in.front(); in.pop_front(); return b; }
  size_t write(const uint8_t* p, size_t n) { written += n; out.append((const char*)p, n); return n; } };
inline HwSerialT Serial1;
struct HardwareSerial : HwSerialT { HardwareSerial(int = 0) {} };   // fw 2.28: the GPS boards' UART2
#define FSPI 1   // fw 2.28: microSD on its own bus
typedef void* QueueHandle_t;
struct Q { std::deque<std::vector<uint8_t>> d; size_t sz; };
inline QueueHandle_t xQueueCreate(int, size_t s) { return new Q{{}, s}; }
inline int xQueueSend(QueueHandle_t q, const void* p, int) { Q* x=(Q*)q; x->d.emplace_back((const uint8_t*)p,(const uint8_t*)p+x->sz); return 1; }
#define pdTRUE 1
inline int xQueueReceive(QueueHandle_t q, void* p, int) { Q* x=(Q*)q; if(x->d.empty()) return 0; memcpy(p,x->d.front().data(),x->sz); x->d.pop_front(); return 1; }
typedef void* TaskHandle_t;   // 0.0.15b: tasks run straight away in the sim
#define pdPASS 1
inline int xTaskCreatePinnedToCore(void (*fn)(void*), const char*, unsigned, void* a, unsigned, TaskHandle_t* h, int) { if (h) *h = (TaskHandle_t)1; fn(a); return pdPASS; }
inline void vTaskDelete(void*) {}
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(x) (void)(x)
#define portEXIT_CRITICAL(x) (void)(x)
inline bool setCpuFrequencyMhz(uint32_t) { return true; }   // fw 2.27
inline uint32_t esp_random() { return 0x2468ACE1u; }   // fw 2.35

inline void esp_fill_random(void* b, size_t n) { for (size_t i = 0; i < n; i++) ((unsigned char*)b)[i] = (unsigned char)(i * 37 + 11); }   // fw 2.43
