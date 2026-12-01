#pragma once
#include "Arduino.h"
enum decode_type_t { UNKNOWN = -1, UNUSED = 0, RC5, RC6, NEC, SONY, PANASONIC, JVC, SAMSUNG, RC5X = 30 };
const uint16_t kRC5Bits = 12, kRC5XBits = 13, kRC6Mode0Bits = 20, kSony12Bits = 12, kSony15Bits = 15, kSony20Bits = 20, kNECBits = 32;
