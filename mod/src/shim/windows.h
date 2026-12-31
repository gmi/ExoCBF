// The few Windows types MinHook's trampoline builder and disassembler use, for the Linux and macOS builds.
#ifndef EXOCBF_SHIM
#define EXOCBF_SHIM
#include <stdint.h>
#include <string.h>
#define VOID void
#define TRUE 1
#define FALSE 0
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
typedef int BOOL; typedef void *LPVOID, *PVOID; typedef const void* LPCVOID; typedef unsigned int UINT; typedef uint8_t UINT8, *PUINT8, BYTE, *LPBYTE, *PBYTE; typedef int8_t INT8; typedef int16_t INT16; typedef uint16_t UINT16; typedef uint32_t UINT32, *PUINT32, DWORD; typedef int32_t INT32, *PINT32; typedef uint64_t UINT64, DWORD64; typedef int64_t INT64;
typedef uintptr_t ULONG_PTR; typedef intptr_t LONG_PTR; typedef size_t SIZE_T;
#define __movsb(d, s, n) memcpy((d), (s), (n))
#define __stosb(d, v, n) memset((d), (v), (n))
#define CopyMemory memcpy
#define ZeroMemory(d, n) memset((d), 0, (n))
#endif
