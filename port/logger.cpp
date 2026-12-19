#include "logger.hpp"

#include "pengvin_mod.h"

#include <mutex>
#include <string>

namespace gta6master_log {
namespace {
const pengvin_host_api_t* g_host = nullptr;
std::mutex g_mutex;
std::vector<std::string> g_recent;
} // namespace

void attach(const pengvin_host_api_t* host) { g_host = host; }

bool initialize() { return true; }
void shutdown() {}

void write(std::string_view message) {
    {
        std::lock_guard lock(g_mutex);
        g_recent.emplace_back(message);
        if (g_recent.size() > 256) g_recent.erase(g_recent.begin(), g_recent.begin() + 64);
    }
    if (g_host && g_host->log) {
        g_host->log(g_host->ctx, PENGVIN_LOG_INFO,
            pengvin_utf8_t{reinterpret_cast<const uint8_t*>(message.data()), message.size()});
    }
}

std::vector<std::string> recent(std::size_t limit) {
    std::lock_guard lock(g_mutex);
    const auto first = g_recent.size() > limit ? g_recent.size() - limit : 0;
    return {g_recent.begin() + static_cast<std::ptrdiff_t>(first), g_recent.end()};
}

std::wstring file_path() { return L""; }

} // namespace gta6master_log
