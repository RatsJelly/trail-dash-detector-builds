#pragma once
#include <SPI.h>
#include <Arduino.h>
#define FILE_APPEND "a"
#define FILE_READ "r"
struct File { explicit operator bool() const { return false; } bool available(){ return false; } size_t readBytesUntil(char, char*, size_t){ return 0; } void close(){} size_t size(){ return 0; } void printf(const char*, ...){}
  size_t write(const uint8_t*, size_t n){ return n; } File openNextFile(){ return {}; } const char* name(){ return ""; } };
extern int simHistFiles; extern unsigned long long simHistBytes;
struct SDT { bool begin(int, SPIClass&){ return true; } File open(const char*, const char* = "r"){ return {}; } bool remove(const char*){ return true; }
  bool exists(const char*){ return true; } bool mkdir(const char*){ return true; } uint64_t totalBytes(){ return 1ULL<<34; } uint64_t usedBytes(){ return 1ULL<<20; } }; extern SDT SD;
