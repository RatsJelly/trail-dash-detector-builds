#include "nfcid.h"

namespace Nfc {
const char* cardType(uint16_t atqa, uint8_t sak, const uint8_t* uid, int uidLen) {
    // a 4-byte ID starting 0x08 is a random one (ISO 14443-3): phones and watches paying make a new one each time
    const bool randomId = uid && uidLen == 4 && uid[0] == 0x08;
    if ((sak & 0x20) && randomId) return "Phone or watch pay";
    switch (sak) {
        case 0x08: case 0x88: return "MIFARE Classic 1K";   // most hotel, gym and office key cards
        case 0x18: return "MIFARE Classic 4K";
        case 0x09: return "MIFARE Mini";
        case 0x10: return "MIFARE Plus 2K";
        case 0x11: return "MIFARE Plus 4K";
        case 0x00: return atqa == 0x0044 && uidLen == 7 ? "NTAG / Ultralight" : "NFC tag";   // stickers, wristbands, tags
        case 0x20: case 0x24:
            if (atqa == 0x0344) return "MIFARE DESFire";   // transit and ID cards
            return uidLen == 4 ? "Bank or ID card" : "Smart card";
        case 0x28: case 0x38: return "Smart card";
        default: return "NFC card";
    }
}
}
