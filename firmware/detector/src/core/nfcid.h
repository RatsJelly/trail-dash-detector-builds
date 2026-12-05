// fw 2.66 (owner chose "Identify cards" for the T-Embed CC1101's PN532): a plain name for an ISO 14443A card or tag from
// what it answers when found (ATQA, SAK and its ID), per NXP AN10833. Only these answers are used: nothing is read
// from the card. Pure: no hardware (host tested).
#pragma once
#include <stdint.h>

namespace Nfc {
/** At most 20 characters, no commas: "MIFARE Classic 1K", "NTAG / Ultralight", "Phone or watch pay", ... */
const char* cardType(uint16_t atqa, uint8_t sak, const uint8_t* uid, int uidLen);
}
