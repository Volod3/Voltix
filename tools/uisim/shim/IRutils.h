#pragma once
#include "IRrecv.h"
inline String typeToString(decode_type_t t, bool = false) { return String(t == NEC ? "NEC" : t == SAMSUNG ? "SAMSUNG" : t == SONY ? "SONY" : t == RC5 ? "RC5" : t == RC6 ? "RC6" : "UNKNOWN"); }
inline uint16_t getCorrectedRawLength(const decode_results* r) { return r->rawlen; }
inline uint16_t* resultToRawArray(const decode_results* r) { uint16_t* a = new uint16_t[r->rawlen + 1]; for (int i = 0; i < r->rawlen; i++) a[i] = (i & 1) ? 560 : (i % 4 ? 1690 : 560); return a; }
