// Checks what the mod accepts as an update. Built and run by tests/test_update.sh.
#include "../mod/src/update.h"
#include <cstdio>
#include <fstream>
#include <sstream>
static int bad; static void check(const char* n, bool ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", n); bad += !ok; }
int main(int, char** a) {
  std::ostringstream o; o << std::ifstream(a[1]).rdbuf(); std::string t = o.str(), key = a[2], other = a[3]; update::Info i; auto read = [&](std::string x, std::string sys = "windows") { i = {}; return update::read(x, sys, i, key.c_str()); };
  auto swap = [&](const char* from, const char* to) { std::string x = t; size_t p = x.find(from); if (p == std::string::npos) { bad++; return x; } return x.replace(p, strlen(from), to); };
  check("signed file is read", read(t) && i.version == "9.8.7" && i.file == "update-windows.dll" && i.size == 5 && i.sha256.size() == 64 && i.notes == "A note, with <b>signs</b>.");
  check("a system that needs the installer", read(t, "linux") && i.file.empty()); check("the Android file", read(t, "android") && i.file == "ExoCBF-android.apk" && i.size == 3); check("a system that is not listed", read(t, "haiku") && i.file.empty());
  check("other key", !update::read(t, "windows", i, other.c_str())); check("the built-in key does not accept the test key's file", !update::read(t, "windows", i));
  check("changed version", !read(swap("9.8.7", "9.9.9"))); read(t); check("changed file name", !read(swap("update-windows", "update-window5"))); check("changed checksum", !read(swap(i.sha256.empty() ? " 5\n" : " 5\n", " 6\n")));
  check("text after the signature", !read(t + "version 99.0.0\n")); check("text before", !read("version 99.0.0\n" + t)); check("second signature line", !read(t + "sig 00\n")); check("no signature", !read(t.substr(0, t.rfind("sig ")))); check("short signature", !read(t.substr(0, t.size() - 10)));
  check("empty answer", !read("")); check("web page instead of the file", !read("<html>\nsig " + std::string(128, 'a'))); check("huge answer", !read(std::string(5000000, 'x') + t)); check("Windows line ends at the end", read(t + "\r\n"));
  check("newer", update::newer("1.5.2", "1.5.1") && update::newer("1.10.0", "1.9.9") && update::newer("2.0.0", "1.99.99")); check("not newer", !update::newer("1.5.1", "1.5.1") && !update::newer("1.5.0", "1.5.1") && !update::newer("1.5", "1.4.0") && !update::newer("1.5.2x", "1.5.1") && !update::newer("", "1.5.1") && !update::newer("-1.0.0", "1.0.0"));
  printf(bad ? "FAILED: %d\n" : "all good, %d failures\n", bad); return bad != 0;
}
