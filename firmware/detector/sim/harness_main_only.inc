#include <functional>
#include <string>
#include <Arduino.h>
uint32_t simMs = 600000; SerialT Serial; FILE* simOut = stdout; int simHistFiles; unsigned long long simHistBytes;
#include <WiFi.h>
#include <SD.h>
WiFiT WiFi; SDT SD;
#include "main.cpp"
