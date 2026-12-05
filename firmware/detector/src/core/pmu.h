// fw 2.28: the T-Beams' power chip. Their LoRa radio, GPS, screen and microSD run from rails of an X-Powers AXP2101
// (T-Beam Supreme, T-Beam v1.2) or AXP192 (T-Beam v1.1), off until switched on. Only the rails a board asks for are
// set to 3.3 V and enabled; the ESP32's own rail is never touched. Pure planning: the I2C writes are done by main.
#pragma once
#include <stddef.h>
#include <stdint.h>

constexpr uint8_t PMU_ADDR = 0x34;
constexpr uint8_t PMU_ID_REG = 0x03;
constexpr uint8_t PMU_ID_AXP2101 = 0x4A;
constexpr uint8_t PMU_ID_AXP192 = 0x03;
// rails a board can ask for (AXP2101 names; on an AXP192, ALDO2 = LDO2 and ALDO3 = LDO3, the rest don't exist)
constexpr uint8_t PMU_ALDO1 = 0x01, PMU_ALDO2 = 0x02, PMU_ALDO3 = 0x04, PMU_ALDO4 = 0x08, PMU_BLDO1 = 0x10;

struct PmuWrite { uint8_t reg; uint8_t value; bool orIn; };   // orIn: OR [value] into what the register holds
/** The register writes for [chipId] and [rails]: voltages first, then the enables. 0 for an unknown chip. */
int pmuPlan(uint8_t chipId, uint8_t rails, PmuWrite* out, int cap);
/** fw 2.78 (blind review): turning those rails off again: each write is an AND mask for the enable register (keep the
 *  bits that are 1). The ESP32's own rail (DCDC1) is never in it. 0 for an unknown chip. */
int pmuOffPlan(uint8_t chipId, uint8_t rails, PmuWrite* out, int cap);
