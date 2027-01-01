#include "net.h"
#include "plat.h"
#ifdef _WIN32
#include <winhttp.h>
#elif defined(__ANDROID__)
#include "android.h"
#else
#include <dlfcn.h>
#include <strings.h>
#endif
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
namespace net {
struct Job { std::string method, path, body, token; std::function<void(Reply)> done; };
static std::mutex mx; static std::condition_variable cv; static std::deque<Job> jobs; static std::deque<std::function<void()>> ready;
static std::string base, token;
// Requests to the leaderboard server are given as a path. A full address goes to someone else, who must never see the player's token.
static bool foreign(const std::string& p) { return !p.empty() && p[0] != '/'; }
static std::string address(const std::string& p) { return foreign(p) ? p : base + p; }
#ifdef _WIN32
struct Url { std::wstring host, path; INTERNET_PORT port; bool tls; };
static Url split(const std::string& u);
static std::wstring wide(const std::string& s) { int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n); return w; }

static Reply run(const Job& j, const std::string& tok) {
  Reply r; HINTERNET s = WinHttpOpen(L"ExoCBF/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0), c = nullptr, q = nullptr;
  if (!s) s = WinHttpOpen(L"ExoCBF/1", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0);
  Url u = split(address(j.path));
  if (s) { WinHttpSetTimeouts(s, 10000, 10000, 30000, 120000); c = WinHttpConnect(s, u.host.c_str(), u.port, 0); }
  if (c) q = WinHttpOpenRequest(c, wide(j.method).c_str(), u.path.c_str(), nullptr, nullptr, nullptr, u.tls ? WINHTTP_FLAG_SECURE : 0);
  if (q) {
    std::wstring h = L"Content-Type: application/octet-stream\r\n"; if (!tok.empty()) h += L"Authorization: Bearer " + wide(tok) + L"\r\n";
    if (WinHttpSendRequest(q, h.c_str(), (DWORD)-1, (void*)j.body.data(), (DWORD)j.body.size(), (DWORD)j.body.size(), 0) && WinHttpReceiveResponse(q, nullptr)) {
      DWORD code = 0, sz = sizeof code; WinHttpQueryHeaders(q, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &sz, nullptr);
      DWORD n; while (WinHttpQueryDataAvailable(q, &n) && n && r.body.size() < 64u << 20) { size_t o = r.body.size(); r.body.resize(o + n); DWORD g = 0; if (!WinHttpReadData(q, &r.body[o], n, &g)) { r.body.resize(o); break; } r.body.resize(o + g); }
      r.status = code;
    } else logf("network error %lu for %s", GetLastError(), j.path.c_str());
  }
  if (q) WinHttpCloseHandle(q); if (c) WinHttpCloseHandle(c); if (s) WinHttpCloseHandle(s);
  return r;
}
#elif defined(__ANDROID__)
#ifdef CBF_SELFTEST                                       // apps may only use https: tests against a server on the PC go past Java
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
static Reply plain(const Job& j, const std::string& tok) {
  Reply r; std::string full = address(j.path), h = full.substr(7), port = "80", path = h.substr(h.find('/')); h = h.substr(0, h.find('/')); size_t c = h.find(':'); if (c != std::string::npos) { port = h.substr(c + 1); h = h.substr(0, c); } addrinfo hint = {}, *a; hint.ai_socktype = SOCK_STREAM; if (getaddrinfo(h.c_str(), port.c_str(), &hint, &a)) return r;
  int s = socket(a->ai_family, SOCK_STREAM, 0); std::string q = j.method + " " + path + " HTTP/1.1\r\nHost: " + h + "\r\nConnection: close\r\n" + (tok.empty() ? "" : "Authorization: Bearer " + tok + "\r\n") + (j.method == "POST" ? "Content-Length: " + std::to_string(j.body.size()) + "\r\n" : "") + "\r\n" + j.body, x; char b[65536]; ssize_t n;
  if (!connect(s, a->ai_addr, a->ai_addrlen)) { for (size_t o = 0; o < q.size() && (n = send(s, &q[o], q.size() - o, MSG_NOSIGNAL)) > 0; o += n) {} while ((n = recv(s, b, sizeof b, 0)) > 0) x.append(b, n); } close(s); freeaddrinfo(a); size_t e = x.find("\r\n\r\n"); if (e != std::string::npos) { r.status = atoi(x.c_str() + 9); r.body = x.substr(e + 4); } return r;
}
#endif
// Java's own HttpURLConnection: it uses the phone's certificates and proxy settings.
static Reply run(const Job& j, const std::string& tok) {
#ifdef CBF_SELFTEST
  if (!address(j.path).compare(0, 7, "http://")) return plain(j, tok);
#endif
  Reply r; JNIEnv* e = android::env(); if (!e || e->PushLocalFrame(64)) return r; auto ok = [&] { return !e->ExceptionCheck(); };
  auto method = [&](jobject o, const char* n, const char* s) { return e->GetMethodID(e->GetObjectClass(o), n, s); }; auto str = [&](const std::string& s) { return e->NewStringUTF(s.c_str()); };
  [&] {
    auto U = e->FindClass("java/net/URL"); auto u = e->NewObject(U, e->GetMethodID(U, "<init>", "(Ljava/lang/String;)V"), str(address(j.path))); if (!ok()) return;
    auto c = e->CallObjectMethod(u, e->GetMethodID(U, "openConnection", "()Ljava/net/URLConnection;")); if (!ok()) return;
    auto H = e->FindClass("java/net/HttpURLConnection"); auto m = [&](const char* n, const char* s) { return e->GetMethodID(H, n, s); };
    auto prop = [&](const char* k, const std::string& v) { e->CallVoidMethod(c, m("setRequestProperty", "(Ljava/lang/String;Ljava/lang/String;)V"), str(k), str(v)); };
    e->CallVoidMethod(c, m("setConnectTimeout", "(I)V"), 10000); e->CallVoidMethod(c, m("setReadTimeout", "(I)V"), 60000); e->CallVoidMethod(c, m("setUseCaches", "(Z)V"), (jboolean)false); e->CallVoidMethod(c, m("setRequestMethod", "(Ljava/lang/String;)V"), str(j.method)); if (!ok()) return;
    prop("User-Agent", "ExoCBF/1"); prop("Accept-Encoding", "identity"); prop("Content-Type", "application/octet-stream"); if (!tok.empty()) prop("Authorization", "Bearer " + tok); if (!ok()) return;
    if (j.method == "POST") {
      e->CallVoidMethod(c, m("setDoOutput", "(Z)V"), (jboolean)true); e->CallVoidMethod(c, m("setFixedLengthStreamingMode", "(I)V"), (jint)j.body.size()); auto o = e->CallObjectMethod(c, m("getOutputStream", "()Ljava/io/OutputStream;")); if (!ok()) return;
      auto a = e->NewByteArray((jsize)j.body.size()); if (!a) return; e->SetByteArrayRegion(a, 0, (jsize)j.body.size(), (const jbyte*)j.body.data()); e->CallVoidMethod(o, method(o, "write", "([B)V"), a); if (!ok()) return; e->CallVoidMethod(o, method(o, "close", "()V")); if (!ok()) return; }
    int code = e->CallIntMethod(c, m("getResponseCode", "()I")); if (!ok()) return;
    auto in = e->CallObjectMethod(c, code >= 400 ? m("getErrorStream", "()Ljava/io/InputStream;") : m("getInputStream", "()Ljava/io/InputStream;")); if (!ok()) return;
    if (in) { auto rd = method(in, "read", "([B)I"); auto a = e->NewByteArray(65536); while (r.body.size() < 64u << 20) { int n = e->CallIntMethod(in, rd, a); if (!ok()) return; if (n <= 0) break; size_t at = r.body.size(); r.body.resize(at + n); e->GetByteArrayRegion(a, 0, n, (jbyte*)&r.body[at]); } e->CallVoidMethod(in, method(in, "close", "()V")); }
    if (ok()) r.status = code;
  }();
  if (auto x = e->ExceptionOccurred()) { e->ExceptionClear(); auto t = (jstring)e->CallObjectMethod(x, method(x, "toString", "()Ljava/lang/String;")); const char* s = t && ok() ? e->GetStringUTFChars(t, nullptr) : nullptr;
    logf("network error: %s for %s", s ? s : "?", j.path.substr(0, j.path.find('?')).c_str()); if (s) e->ReleaseStringUTFChars(t, s); e->ExceptionClear(); r = Reply(); }
  e->PopLocalFrame(nullptr); return r;
}
#else
// libcurl is part of macOS and of every desktop Linux (and the Steam runtime). It is loaded when needed, so the mod has no dependency on one version of it.
static size_t take(char* p, size_t a, size_t b, void* to) { auto s = (std::string*)to; if (s->size() > 64u << 20) return 0; s->append(p, a * b); return a * b; }
static Reply run(const Job& j, const std::string& tok) {
  Reply r; static void* lib = [] { void* h = nullptr; for (auto n : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.4.dylib", "/usr/lib/libcurl.4.dylib"}) if (!h) h = dlopen(n, RTLD_NOW | RTLD_LOCAL); if (!h) logf("libcurl not found: %s", dlerror()); return h; }(); if (!lib) return r;
  static auto init = (void* (*)())dlsym(lib, "curl_easy_init"); static auto set = (int (*)(void*, int, ...))dlsym(lib, "curl_easy_setopt"); static auto go = (int (*)(void*))dlsym(lib, "curl_easy_perform"); static auto info = (int (*)(void*, int, ...))dlsym(lib, "curl_easy_getinfo");
  static auto done = (void (*)(void*))dlsym(lib, "curl_easy_cleanup"); static auto add = (void* (*)(void*, const char*))dlsym(lib, "curl_slist_append"); static auto drop = (void (*)(void*))dlsym(lib, "curl_slist_free_all"); static auto text = (const char* (*)(int))dlsym(lib, "curl_easy_strerror");
  void* c = init ? init() : nullptr; if (!c) return r; std::string url = address(j.path), auth = "Authorization: Bearer " + tok; void* h = add(nullptr, "Content-Type: application/octet-stream"); h = add(h, "Expect:"); if (!tok.empty()) h = add(h, auth.c_str());
  set(c, 10002, url.c_str()); set(c, 10023, h); set(c, 99, 1L); set(c, 10018, "ExoCBF/1"); set(c, 78, 10L); set(c, 13, 120L); set(c, 20011, take); set(c, 10001, &r.body); set(c, 52, 1L); set(c, 68, 5L); if (!url.compare(0, 8, "https://")) set(c, 182, 2L);   // URL HTTPHEADER NOSIGNAL USERAGENT CONNECTTIMEOUT TIMEOUT WRITEFUNCTION WRITEDATA FOLLOWLOCATION MAXREDIRS REDIR_PROTOCOLS = https
  if (j.method == "POST") { set(c, 47, 1L); set(c, 30120, (long long)j.body.size()); set(c, 10015, j.body.data()); }                                                           // POST POSTFIELDSIZE_LARGE POSTFIELDS
  int e = go(c); if (e == 0) { long code = 0; info(c, 0x200002, &code); r.status = (int)code; } else { r.body.clear(); logf("network error: %s for %s", text(e), j.path.substr(0, j.path.find('?')).c_str()); }
  drop(h); done(c); return r;
}
#endif
static void worker() {
  for (;;) {
    Job j; std::string t; { std::unique_lock l(mx); cv.wait(l, [] { return !jobs.empty(); }); j = std::move(jobs.front()); jobs.pop_front(); t = foreign(j.path) ? "" : j.token; }
    Reply r = run(j, t); std::lock_guard l(mx); ready.push_back([d = std::move(j.done), r = std::move(r)] { if (d) d(r); });
  }
}
#ifdef _WIN32
static Url split(const std::string& u) {
  Url r; r.tls = u.rfind("https://", 0) == 0; size_t p = u.find("://"); std::string rest = p == std::string::npos ? u : u.substr(p + 3); size_t sl = rest.find('/'); r.path = sl == std::string::npos ? L"/" : wide(rest.substr(sl)); rest = rest.substr(0, sl);
  r.port = r.tls ? 443 : 80; size_t c = rest.rfind(':'); if (c != std::string::npos) { r.port = (INTERNET_PORT)atoi(rest.c_str() + c + 1); rest = rest.substr(0, c); } r.host = wide(rest); return r;
}
#endif
static void begin() { static bool started; if (!started) { started = true; for (int i = 0; i < 2; i++) std::thread(worker).detach(); } }
void configure(const std::string& u) { base = u; }
void setToken(const std::string& t) { token = t; }
bool configured() { return !base.empty(); }
void requestAs(const std::string& t, std::string m, std::string p, std::string b, std::function<void(Reply)> d) { begin(); { std::lock_guard l(mx); jobs.push_back({std::move(m), std::move(p), std::move(b), t, std::move(d)}); } cv.notify_one(); }
void request(std::string m, std::string p, std::string b, std::function<void(Reply)> d) { requestAs(token, std::move(m), std::move(p), std::move(b), std::move(d)); }
void pump() { for (;;) { std::function<void()> f; { std::lock_guard l(mx); if (ready.empty()) return; f = std::move(ready.front()); ready.pop_front(); } f(); } }
}
std::string jsonStr(const std::string& s) {
  std::string r = "\""; char b[8];
  for (unsigned char c : s) { if (c == '"' || c == '\\') { r += '\\'; r += c; } else if (c < 32) { snprintf(b, 8, "\\u%04x", c); r += b; } else r += c; }
  return r + "\"";
}
std::string jsonGet(const std::string& j, const std::string& k) {
  size_t p = j.find("\"" + k + "\""); if (p == std::string::npos) return ""; p = j.find(':', p); if (p == std::string::npos) return "";
  p = j.find_first_not_of(" \t\r\n", p + 1); if (p == std::string::npos) return "";
  if (j[p] != '"') return j.substr(p, j.find_first_of(",}] \r\n", p) - p);
  std::string r; for (p++; p < j.size() && j[p] != '"'; p++) { if (j[p] == '\\' && p + 1 < j.size()) { p++; r += j[p] == 'n' ? '\n' : j[p]; } else r += j[p]; } return r;
}
