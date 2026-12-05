#pragma once
#include "SD.h"
// fw 2.32: the sim's stand-in for the board's flash (FAT and LittleFS areas): never mounts, so the sim uses the card
struct FlashT { bool begin(bool = false, const char* = nullptr, int = 10, const char* = nullptr){ return false; } File open(const char*, const char* = "r"){ return {}; } bool remove(const char*){ return true; }
  uint64_t totalBytes(){ return 0; } };
inline FlashT FFat;
