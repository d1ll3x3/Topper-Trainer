#pragma once
// Stand-ins for the few Win32 calls the trainer's feature code makes, so that code builds as a native
// Linux mod for PengVIn. Only what those files use; anything else is a compile error on purpose.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <ctime>
#include <string>
#include <unistd.h>

using DWORD = std::uint32_t;
using WORD = std::uint16_t;
using LONG = std::int32_t;
using BOOL = int;
using SIZE_T = std::size_t;
using HANDLE = void*;
using HWND = void*;
using HMODULE = void*;
using LANGID = std::uint16_t;
#define TRUE 1
#define FALSE 0

struct MEMORY_BASIC_INFORMATION {
    void* BaseAddress;
    void* AllocationBase;
    DWORD AllocationProtect;
    SIZE_T RegionSize;
    DWORD State;
    DWORD Protect;
    DWORD Type;
};
#define MEM_COMMIT 0x1000
#define MEM_FREE 0x10000
#define PAGE_NOACCESS 0x01
#define PAGE_READONLY 0x02
#define PAGE_READWRITE 0x04
#define PAGE_WRITECOPY 0x08
#define PAGE_EXECUTE 0x10
#define PAGE_EXECUTE_READ 0x20
#define PAGE_EXECUTE_READWRITE 0x40
#define PAGE_EXECUTE_WRITECOPY 0x80
#define PAGE_GUARD 0x100

#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_SPACE 0x20
#define VK_RBUTTON 0x02

// Implemented in win32.cpp.
std::uint64_t GetTickCount64();
SIZE_T VirtualQuery(const void* address, MEMORY_BASIC_INFORMATION* info, SIZE_T length);
DWORD GetEnvironmentVariableW(const wchar_t* name, wchar_t* buffer, DWORD size);
BOOL MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD flags);
BOOL MoveFileExW(const char* from, const char* to, DWORD flags);
BOOL MoveFileExW(const wchar_t* from, const char* to, DWORD flags);  // std::filesystem::path is narrow here
#define MOVEFILE_REPLACE_EXISTING 1
#define MOVEFILE_WRITE_THROUGH 8

inline void Sleep(DWORD ms) { usleep(static_cast<useconds_t>(ms) * 1000); }
inline DWORD GetCurrentProcessId() { return static_cast<DWORD>(getpid()); }
short GetAsyncKeyState(int vk);

template<std::size_t N>
inline int sprintf_s(char (&buffer)[N], const char* format, ...) {
    va_list args;
    va_start(args, format);
    const int written = std::vsnprintf(buffer, N, format, args);
    va_end(args);
    return written;
}

// The saved locations file is guarded against two game instances; a mod runs in one process.
inline HANDLE CreateMutexW(void*, BOOL, const wchar_t*) { return reinterpret_cast<HANDLE>(1); }
inline DWORD WaitForSingleObject(HANDLE, DWORD) { return 0; }
inline BOOL ReleaseMutex(HANDLE) { return TRUE; }
inline BOOL CloseHandle(HANDLE) { return TRUE; }
#define WAIT_OBJECT_0 0
#define WAIT_ABANDONED 0x80

// i18n.cpp's language preference lived in the registry; here it is always the system default.
using HKEY = void*;
#define HKEY_CURRENT_USER nullptr
#define RRF_RT_REG_SZ 2
#define REG_SZ 1
#define ERROR_SUCCESS 0
inline LONG RegGetValueW(HKEY, const wchar_t*, const wchar_t*, DWORD, void*, void*, DWORD*) { return 2; }
inline LONG RegSetKeyValueW(HKEY, const wchar_t*, const wchar_t*, DWORD, const void*, DWORD) { return 2; }
inline LANGID GetUserDefaultUILanguage() { return 0x0409; }
#define PRIMARYLANGID(l) ((l) & 0x3ff)
#define SUBLANGID(l) ((l) >> 10)
#define LANG_CHINESE 0x04
#define SUBLANG_CHINESE_SIMPLIFIED 0x02
#define SUBLANG_CHINESE_SINGAPORE 0x04
using ULONGLONG = std::uint64_t;
using ULONG = std::uint32_t;
using UINT = unsigned int;
using BYTE = std::uint8_t;

// The mod runs inside the title's process, which has the focus whenever its script thread runs a tick; the
// trainer's own menu window does not exist here.
inline HWND GetForegroundWindow() { return reinterpret_cast<HWND>(1); }
inline DWORD GetWindowThreadProcessId(HWND, DWORD* pid) { if (pid) *pid = GetCurrentProcessId(); return 1; }
BOOL IsWindowVisible(HWND);   // The trainer menu window: visible while the in-game menu is open.
#include "pv_guard.hpp"   // PV_TRY { ... } else { ... }: what the sources use in place of __try/__except
#include "windows_compat.hpp"
#ifndef EXCEPTION_EXECUTE_HANDLER
#define EXCEPTION_EXECUTE_HANDLER 1
#endif
