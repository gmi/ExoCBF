// The few ARM64 instructions the mod has to understand: to move the first instruction of a hooked function,
// and to find where the physics code loads its per-tick constants.
#pragma once
#include <cstdint>
#include <cstring>
namespace arm64 {
inline int64_t sext(uint64_t v, int bits) { return (int64_t)(v << (64 - bits)) >> (64 - bits); }
inline bool isB(uint32_t i) { return (i & 0xFC000000) == 0x14000000; }
inline bool isBl(uint32_t i) { return (i & 0xFC000000) == 0x94000000; }
inline bool isBcond(uint32_t i) { return (i & 0xFF000000) == 0x54000000; }
inline bool isCb(uint32_t i) { return (i & 0x7E000000) == 0x34000000; }            // cbz, cbnz
inline bool isTb(uint32_t i) { return (i & 0x7E000000) == 0x36000000; }            // tbz, tbnz
inline bool isAdr(uint32_t i) { return (i & 0x9F000000) == 0x10000000; }
inline bool isAdrp(uint32_t i) { return (i & 0x9F000000) == 0x90000000; }
inline bool isLit(uint32_t i) { return (i & 0x3B000000) == 0x18000000; }           // ldr from an address near the code
inline uint64_t target(const uint32_t* p) {                                        // what the instruction points at
  uint32_t i = *p; uint64_t a = (uint64_t)p;
  if (isB(i) || isBl(i)) return a + (sext(i & 0x3FFFFFF, 26) << 2);
  if (isBcond(i) || isCb(i) || isLit(i)) return a + (sext(i >> 5 & 0x7FFFF, 19) << 2);
  if (isTb(i)) return a + (sext(i >> 5 & 0x3FFF, 14) << 2);
  int64_t im = sext((uint64_t)(i >> 5 & 0x7FFFF) << 2 | (i >> 29 & 3), 21);
  return isAdr(i) ? a + im : isAdrp(i) ? (a & ~0xFFFull) + ((uint64_t)im << 12) : 0;
}
// jump through x17, the register the ABI sets aside for this
inline uint32_t* jump(uint32_t* o, uint64_t to) { *o++ = 0x58000051; *o++ = 0xD61F0220; memcpy(o, &to, 8); return o + 2; }   // ldr x17, #8; br x17; address
// Writes the instruction at p so that it does the same at another address. Returns the next free place, or null.
inline uint32_t* move(const uint32_t* p, uint32_t* o) {
  uint32_t i = *p; uint64_t t = target(p);
  if (isB(i)) return jump(o, t);
  if (isBl(i)) { *o++ = 0x58000071; *o++ = 0xD63F0220; *o++ = 0x14000003; memcpy(o, &t, 8); return o + 2; }                       // ldr x17, #12; blr x17; b over the address
  if (isBcond(i) || isCb(i)) { *o++ = (i & ~(0x7FFFFu << 5)) | 2u << 5; *o++ = 0x14000005; return jump(o, t); }                   // taken: to the jump; not taken: over it
  if (isTb(i)) { *o++ = (i & ~(0x3FFFu << 5)) | 2u << 5; *o++ = 0x14000005; return jump(o, t); }
  if (isAdr(i) || isAdrp(i)) { *o++ = 0x58000040 | (i & 31); *o++ = 0x14000003; memcpy(o, &t, 8); return o + 2; }                  // ldr xd, #8; b over the value
  if (isLit(i)) return nullptr;                                                                                                // not used at the start of game functions
  *o = i; return o + 1;
}
}
