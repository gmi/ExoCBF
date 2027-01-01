// Do two colliders touch when they are placed at given positions? Unity has a function for that (Collider2D.Distance), but leaves it out of
// the Android version of the game, because the game itself does not use it. This is the same test on the shapes of Unity's physics
// library, Box2D: every shape is a circle, or a convex polygon or line with slightly rounded corners.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
namespace shapes {
struct P { double x, y; }; struct Shape { std::vector<P> v; double r; };
template <class T> T rd(const void* p, int o) { T v; memcpy(&v, (const char*)p + o, sizeof v); return v; }
// Unity 6000.3: Collider2D {+68 fixtures, +78 count}; b2Fixture {+20 body, +28 shape}; b2Body {+0 type, +c position, sine, cosine}
inline void* bodyOf(const void* collider) { return rd<uint64_t>(collider, 0x78) ? rd<void*>(rd<void**>(collider, 0x68)[0], 0x20) : nullptr; }
inline bool fixed(const void* collider) {                // no body of its own: its shapes hang on one shared body that never moves
  void* b = bodyOf(collider); return b && rd<int>(b, 0) == 0 && rd<float>(b, 0xC) == 0 && rd<float>(b, 0x10) == 0 && rd<float>(b, 0x14) == 0 && rd<float>(b, 0x18) == 1; }
inline bool read(const void* collider, const float* pos, float degrees, std::vector<Shape>& out) {
  uint64_t n = rd<uint64_t>(collider, 0x78); auto f = rd<void**>(collider, 0x68); if (!n || n > 256) return false; double a = degrees * 0.017453292519943295, s = sin(a), c = cos(a);
  auto place = [&](const void* p, int o) { double x = rd<float>(p, o), y = rd<float>(p, o + 4); return P{c * x - s * y + pos[0], s * x + c * y + pos[1]}; };
  for (uint64_t i = 0; i < n; i++) { void* sh = rd<void*>(f[i], 0x28); if (!sh) return false; int type = rd<int>(sh, 8); double r = rd<float>(sh, 12); if (!(r >= 0 && r < 1e6)) return false; Shape q; q.r = r;
    if (type == 0) q.v = {place(sh, 16)};                                                                                      // circle
    else if (type == 1) q.v = {place(sh, 16), place(sh, 24)};                                                                  // edge
    else if (type == 2) { int k = rd<int>(sh, 152); if (k < 1 || k > 8) return false; for (int j = 0; j < k; j++) q.v.push_back(place(sh, 24 + 8 * j)); }      // polygon
    else if (type == 3) { auto v = rd<char*>(sh, 16); int k = rd<int>(sh, 24); if (!v || k < 2 || k > 100000) return false; for (int j = 0; j + 1 < k; j++) { Shape e; e.r = r; e.v = {place(v, 8 * j), place(v, 8 * j + 8)}; out.push_back(e); } continue; }   // chain
    else return false;
    out.push_back(q); }
  return true;
}
inline double toSegment(P p, P a, P b) { double dx = b.x - a.x, dy = b.y - a.y, l = dx * dx + dy * dy, t = l > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l, 0.0, 1.0) : 0; return hypot(p.x - a.x - t * dx, p.y - a.y - t * dy); }
inline bool separated(const Shape& A, const Shape& B) {  // is one of A's sides a line between the two?
  size_t n = A.v.size(); for (size_t i = 0; i < n; i++) { P a = A.v[i], b = A.v[(i + 1) % n]; double nx = b.y - a.y, ny = a.x - b.x, hiA = -1e300, loA = 1e300, hiB = -1e300, loB = 1e300;
    for (auto& p : A.v) { double d = nx * p.x + ny * p.y; hiA = std::max(hiA, d); loA = std::min(loA, d); } for (auto& p : B.v) { double d = nx * p.x + ny * p.y; hiB = std::max(hiB, d); loB = std::min(loB, d); } if (hiA < loB || hiB < loA) return true; }
  return false; }
inline double gap(const Shape& A, const Shape& B) {      // <= 0: they touch
  size_t n = A.v.size(), m = B.v.size(); double d = 1e300; for (size_t i = 0; i < n; i++) for (size_t j = 0; j < m; j++) { d = std::min(d, toSegment(A.v[i], B.v[j], B.v[(j + 1) % m])); d = std::min(d, toSegment(B.v[j], A.v[i], A.v[(i + 1) % n])); }
  if (n > 1 && m > 1 ? !separated(A, B) && !separated(B, A) : n > 2 ? !separated(A, B) : m > 2 ? !separated(B, A) : false) return -A.r - B.r;
  return d - A.r - B.r; }
// 1: touch, 0: do not touch, -1: the shapes could not be read
inline int touch(const void* a, const float* pa, float ra, const void* b, const float* pb, float rb) {
  static thread_local std::vector<Shape> A, B; A.clear(); B.clear(); if (!read(a, pa, ra, A) || !read(b, pb, rb, B)) return -1; for (auto& x : A) for (auto& y : B) if (gap(x, y) <= 0) return 1; return 0; }
}
