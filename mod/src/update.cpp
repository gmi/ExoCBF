#include "update.h"
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <vector>
extern "C" {
#include "../third_party/tweetnacl/tweetnacl.h"
void randombytes(unsigned char*, unsigned long long) { abort(); }             // only needed to make keys, which the mod never does
}
namespace update {
static bool unhex(const std::string& h, std::vector<unsigned char>& out) {
  out.clear(); if (h.size() % 2) return false; auto v = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
  for (size_t i = 0; i < h.size(); i += 2) { int a = v(h[i]), b = v(h[i + 1]); if (a < 0 || b < 0) return false; out.push_back((unsigned char)(a * 16 + b)); } return true;
}
static bool parts(const std::string& v, int (&n)[3]) { char end; return v.size() < 16 && sscanf(v.c_str(), "%4d.%4d.%4d%c", &n[0], &n[1], &n[2], &end) == 3 && n[0] >= 0 && n[1] >= 0 && n[2] >= 0; }
bool newer(const std::string& a, const std::string& b) { int x[3], y[3]; if (!parts(a, x) || !parts(b, y)) return false; for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] > y[i]; return false; }
bool read(const std::string& text, const std::string& system, Info& out, const char* key) {
  size_t at = text.rfind("\nsig "); if (text.size() > 20000 || at == std::string::npos) return false; std::string body = text.substr(0, at + 1), sig = text.substr(at + 5); while (!sig.empty() && (sig.back() == '\n' || sig.back() == '\r')) sig.pop_back();
  std::vector<unsigned char> s, k; if (!unhex(sig, s) || s.size() != 64 || !unhex(key, k) || k.size() != 32) return false;
  std::vector<unsigned char> sm = s; sm.insert(sm.end(), body.begin(), body.end()); std::vector<unsigned char> m(sm.size()); unsigned long long n; if (crypto_sign_open(m.data(), &n, sm.data(), sm.size(), k.data())) return false;
  std::istringstream f(body); std::string l; Info r; bool head = false; int v[3];
  while (std::getline(f, l)) { std::istringstream w(l); std::string a; w >> a;
    if (a == "exocbf-update") { int q = 0; w >> q; head = q == 1; } else if (a == "version") w >> r.version; else if (a == "notes") r.notes = l.size() > 6 ? l.substr(6, 200) : "";
    else if (a == system) { w >> r.file >> r.sha256 >> r.size; if (r.file == "installer") r.file.clear(); else if (r.file.empty() || r.file.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.") != std::string::npos || r.sha256.size() != 64 || !r.size || r.size > 32u << 20) return false; } }
  if (!head || !parts(r.version, v)) return false; out = r; return true;
}
}
