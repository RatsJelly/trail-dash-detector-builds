#pragma once
struct SPIClass { SPIClass(int = 0){} void begin(int = -1, int = -1, int = -1, int = -1) {} };
inline SPIClass SPI;   // fw 2.5: boards with microSD on the screen bus
