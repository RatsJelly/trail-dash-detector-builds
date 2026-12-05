// fw 2.29: host stand-in for the SDMMC card (the Freenove S3 2.8"): the same file calls as SD.
#pragma once
#include "SD.h"
struct SDMMCT : SDT { bool setPins(int, int, int) { return true; } bool begin(const char*, bool) { return true; } };
inline SDMMCT SD_MMC;
