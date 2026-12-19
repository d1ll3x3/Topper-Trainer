#include "windows.h"

#include "native_invoker.hpp"
#include "pengvin_mod.h"

#include <sys/mman.h>
#include <atomic>
#include <cwchar>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace {
std::string narrow(const wchar_t* text) {
    std::string out;
    for (; text && *text; ++text) {
        const std::uint32_t c = static_cast<std::uint32_t>(*text);
        if (c < 0x80) out += static_cast<char>(c);
        else if (c < 0x800) { out += static_cast<char>(0xC0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { out += static_cast<char>(0xE0 | (c >> 12)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
        else { out += static_cast<char>(0xF0 | (c >> 18)); out += static_cast<char>(0x80 | ((c >> 12) & 0x3F)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
    }
    return out;
}
const pengvin_host_api_t* g_host = nullptr;
std::wstring g_data_dir;
} // namespace

namespace pv_win32 {
std::atomic<bool> g_menu_visible{false};
void set_menu_visible(bool visible) { g_menu_visible.store(visible); }
void attach(const pengvin_host_api_t* host) {
    g_host = host;
    const std::string dir(reinterpret_cast<const char*>(host->data_dir.data), host->data_dir.len);
    g_data_dir.clear();
    for (unsigned char c : dir) g_data_dir += static_cast<wchar_t>(c);   // paths here are ASCII
}
} // namespace pv_win32

std::uint64_t GetTickCount64() {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<std::uint64_t>(now.tv_sec) * 1000u + static_cast<std::uint64_t>(now.tv_nsec) / 1000000u;
}

// The title's image answers like a committed, executable range of one allocation; any other address
// answers by whether the host can read it. This is the only question the feature code asks.
SIZE_T VirtualQuery(const void* address, MEMORY_BASIC_INFORMATION* info, SIZE_T) {
    if (!g_host || !info) return 0;
    const auto value = reinterpret_cast<std::uintptr_t>(address);
    const auto base = g_host->title_base;
    const auto size = g_host->title_image_size;
    std::memset(info, 0, sizeof(*info));
    if (value >= base && value < base + size) {
        info->BaseAddress = reinterpret_cast<void*>(value & ~std::uintptr_t{0xfff});
        info->AllocationBase = reinterpret_cast<void*>(base);
        info->RegionSize = base + size - (value & ~std::uintptr_t{0xfff});
        info->State = MEM_COMMIT;
        info->Protect = PAGE_EXECUTE_READWRITE;
        return sizeof(*info);
    }
    const auto page = value & ~std::uintptr_t{0xfff};
    info->BaseAddress = reinterpret_cast<void*>(page);
    info->AllocationBase = reinterpret_cast<void*>(page);
    info->RegionSize = 0x1000;
    if (g_host->memory.is_readable(page, 1)) {
        info->State = MEM_COMMIT;
        info->Protect = PAGE_READWRITE;
    } else {
        info->State = MEM_FREE;
        info->Protect = PAGE_NOACCESS;
    }
    return sizeof(*info);
}

DWORD GetEnvironmentVariableW(const wchar_t* name, wchar_t* buffer, DWORD size) {
    std::wstring value;
    if (name && std::wcscmp(name, L"LOCALAPPDATA") == 0) {
        value = g_data_dir;
    } else if (name) {
        const std::string key = narrow(name);
        if (const char* found = std::getenv(key.c_str())) for (const char* p = found; *p; ++p) value += static_cast<wchar_t>(static_cast<unsigned char>(*p));
    }
    if (value.empty()) return 0;
    if (!buffer || size <= value.size()) return static_cast<DWORD>(value.size() + 1);
    std::wmemcpy(buffer, value.c_str(), value.size() + 1);
    return static_cast<DWORD>(value.size());
}

BOOL MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD) {
    return MoveFileExW(narrow(from).c_str(), narrow(to).c_str(), 0);
}

BOOL MoveFileExW(const char* from, const char* to, DWORD) {
    std::error_code error;
    std::filesystem::rename(from, to, error);
    return error ? FALSE : TRUE;
}

short GetAsyncKeyState(int vk) {
    if (!g_host || !g_host->input.is_key_down || vk <= 0 || vk > 0xff) return 0;
    return g_host->input.is_key_down(static_cast<std::uint8_t>(vk)) ? static_cast<short>(0x8000) : 0;
}

BOOL IsWindowVisible(HWND) { return pv_win32::g_menu_visible.load() ? TRUE : FALSE; }

BOOL MoveFileExW(const wchar_t* from, const char* to, DWORD flags) {
    return MoveFileExW(narrow(from).c_str(), to, flags);
}
