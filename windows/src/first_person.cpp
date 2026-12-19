#include "first_person.hpp"

#include "logger.hpp"

#include <windows.h>

#include <atomic>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <string>
#include <thread>

namespace first_person {
namespace {

constexpr wchar_t kFile[] = L"data\\7952987A\\settings.ini";
constexpr long long kCacheMs = 200;
constexpr std::uint8_t kVkF7 = 0x76;

std::atomic<int> g_state{0};        // 0 desconocido, 1 apagada, 2 encendida
std::atomic<long long> g_read_ms{-100000};
std::atomic<bool> g_toggling{false};

long long now_ms() noexcept {
    return static_cast<long long>(GetTickCount64());
}

std::string trim(std::string text) {
    const auto not_space = [](unsigned char c) { return !std::isspace(c); };
    while (!text.empty() && !not_space(static_cast<unsigned char>(text.front()))) text.erase(text.begin());
    while (!text.empty() && !not_space(static_cast<unsigned char>(text.back()))) text.pop_back();
    return text;
}

// true si se encontro la clave; on dice si esta encendida.
bool read_file(bool& on) {
    std::ifstream file(kFile, std::ios::binary);
    if (!file) return false;
    std::string line;
    bool found = false;
    while (std::getline(file, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        if (trim(line.substr(0, eq)) != "first_person") continue;
        std::string value = line.substr(eq + 1);
        if (const auto cut = value.find_first_of(";#"); cut != std::string::npos) value.resize(cut);
        value = trim(value);
        on = value == "on" || value == "1" || value == "true";
        found = true;
    }
    return found;
}

void refresh() noexcept {
    bool on = false;
    const int state = read_file(on) ? (on ? 2 : 1) : 0;
    g_state.store(state, std::memory_order_release);
    g_read_ms.store(now_ms(), std::memory_order_release);
}

} // namespace

const wchar_t* file() noexcept { return kFile; }

bool available() noexcept {
    return GetFileAttributesW(kFile) != INVALID_FILE_ATTRIBUTES;
}

State state() noexcept {
    if (now_ms() - g_read_ms.load(std::memory_order_acquire) > kCacheMs) refresh();
    switch (g_state.load(std::memory_order_acquire)) {
        case 1: return State::Off;
        case 2: return State::On;
        default: return State::Unknown;
    }
}

bool toggle() noexcept {
    if (g_toggling.exchange(true)) return false;
    const int before = g_state.load(std::memory_order_acquire);
    std::thread([before] {
        // F7 como lo pulsaria el usuario: larp lo ve con GetAsyncKeyState en su
        // sondeo de entrada y lo trata como la fila del F10.
        keybd_event(kVkF7, 0, 0, 0);
        Sleep(70);
        keybd_event(kVkF7, 0, KEYEVENTF_KEYUP, 0);
        // larp guarda el archivo al cambiar; deja margen y vuelve a leerlo.
        Sleep(220);
        g_read_ms.store(-100000, std::memory_order_release);
        refresh();
        if (g_state.load(std::memory_order_acquire) == before) {
            gta6master_log::write(
                "first person: F7 did not change the option (is larp in the foreground, and F7 free?)");
        }
        g_toggling.store(false, std::memory_order_release);
    }).detach();
    return true;
}

} // namespace first_person
