#include "plat.h"
std::string utf8(const char16_t* s, size_t n) {
  std::string r;
  for (size_t i = 0; i < n; i++) {
    uint32_t c = s[i]; if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00); else if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
    if (c < 0x80) r += (char)c; else if (c < 0x800) { r += (char)(0xC0 | c >> 6); r += (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { r += (char)(0xE0 | c >> 12); r += (char)(0x80 | (c >> 6 & 63)); r += (char)(0x80 | (c & 63)); }
    else { r += (char)(0xF0 | c >> 18); r += (char)(0x80 | (c >> 12 & 63)); r += (char)(0x80 | (c >> 6 & 63)); r += (char)(0x80 | (c & 63)); }
  }
  return r;
}
std::u16string utf16(const std::string& s) {
  std::u16string r; size_t i = 0;
  while (i < s.size()) {
    unsigned char b = s[i++]; int n = b < 0x80 ? 0 : b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : b >= 0xC0 ? 1 : -1; if (n < 0) { r += u'\uFFFD'; continue; }
    uint32_t c = n == 0 ? b : b & (0x3F >> n); while (n-- && i < s.size() && (s[i] & 0xC0) == 0x80) c = c << 6 | (s[i++] & 63);
    if (c >= 0x10000) { c -= 0x10000; r += (char16_t)(0xD800 + (c >> 10)); r += (char16_t)(0xDC00 + (c & 1023)); } else r += (char16_t)c;
  }
  return r;
}
namespace plat {
std::string sha256(const std::string& d) {
  static const uint32_t K[64] = {0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
  uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19}; auto rot = [](uint32_t x, int n) { return x >> n | x << (32 - n); };
  auto block = [&](const unsigned char* p) { uint32_t w[64], v[8]; for (int i = 0; i < 16; i++) w[i] = p[4*i] << 24 | p[4*i+1] << 16 | p[4*i+2] << 8 | p[4*i+3];
    for (int i = 16; i < 64; i++) w[i] = w[i-16] + (rot(w[i-15],7) ^ rot(w[i-15],18) ^ w[i-15] >> 3) + w[i-7] + (rot(w[i-2],17) ^ rot(w[i-2],19) ^ w[i-2] >> 10);
    for (int i = 0; i < 8; i++) v[i] = h[i];
    for (int i = 0; i < 64; i++) { uint32_t a = v[7] + (rot(v[4],6) ^ rot(v[4],11) ^ rot(v[4],25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i], b = (rot(v[0],2) ^ rot(v[0],13) ^ rot(v[0],22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2])); for (int j = 7; j; j--) v[j] = v[j-1]; v[4] += a; v[0] = a + b; }
    for (int i = 0; i < 8; i++) h[i] += v[i]; };
  auto p = (const unsigned char*)d.data(); size_t n = d.size(), i = 0; for (; i + 64 <= n; i += 64) block(p + i);
  unsigned char t[128] = {}; size_t r = n - i; for (size_t k = 0; k < r; k++) t[k] = p[i + k]; t[r] = 0x80; size_t e = r < 56 ? 64 : 128; uint64_t bits = (uint64_t)n * 8; for (int k = 0; k < 8; k++) t[e - 1 - k] = (unsigned char)(bits >> 8 * k); block(t); if (e == 128) block(t + 64);
  std::string s; char x[9]; for (auto v : h) { snprintf(x, 9, "%08x", v); s += x; } return s;
}
}
