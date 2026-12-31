/* Replaces the game's own start program on Linux and macOS. That one does nothing but call PlayerMain in Unity's library;
   this one loads the mod first. If the mod is missing or fails, the game starts unmodified. */
#include <dlfcn.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#define UNITY "/../Frameworks/UnityPlayer.dylib"
#define MOD "/../Frameworks/libexocbf.dylib"
#define PLAYER_MAIN "_Z10PlayerMainiPPKc"
#else
#include <unistd.h>
#define UNITY "/UnityPlayer.so"
#define MOD "/libexocbf.so"
#define PLAYER_MAIN "_Z10PlayerMainiPPc"
#endif
int main(int argc, char** argv) {
  static char exe[4096], real[4096], path[4400]; char* dir;
#ifdef __APPLE__
  uint32_t n = sizeof exe; if (_NSGetExecutablePath(exe, &n)) return 1; if (!realpath(exe, real)) return 1;
#else
  ssize_t n = readlink("/proc/self/exe", real, sizeof real - 1); if (n <= 0) return 1; real[n] = 0;
#endif
  dir = strdup(dirname(real));
  snprintf(path, sizeof path, "%s%s", dir, MOD); void* mod = dlopen(path, RTLD_NOW | RTLD_LOCAL);
  if (mod) { void (*start)(const char*) = (void (*)(const char*))dlsym(mod, "exocbf_start"); if (start) start(dir); } else fprintf(stderr, "ExoCBF: %s\n", dlerror());
  snprintf(path, sizeof path, "%s%s", dir, UNITY); void* unity = dlopen(path, RTLD_NOW | RTLD_GLOBAL); if (!unity) { fprintf(stderr, "%s\n", dlerror()); return 1; }
  int (*player)(int, char**) = (int (*)(int, char**))dlsym(unity, PLAYER_MAIN); if (!player) { fprintf(stderr, "%s\n", dlerror()); return 1; }
  return player(argc, argv);
}
