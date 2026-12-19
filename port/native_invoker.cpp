#include "native_invoker.hpp"

#include "pengvin_mod.h"

#include <atomic>
#include <deque>
#include <mutex>

namespace native_invoker {
namespace {

const pengvin_host_api_t* g_host = nullptr;
std::atomic<bool> g_ready{false};
std::mutex g_queue_mutex;
std::deque<std::function<void()>> g_queue;

void present(CallContext*) {}

} // namespace

namespace pv {

void attach(const pengvin_host_api_t* host) noexcept { g_host = host; }
void mark_ready() noexcept { g_ready.store(true, std::memory_order_release); }

void drain() {
    std::deque<std::function<void()>> batch;
    {
        std::lock_guard lock(g_queue_mutex);
        batch.swap(g_queue);
    }
    for (auto& callback : batch) callback();
}

bool call(std::uint64_t hash, const std::uint64_t* args, std::size_t count, std::uint64_t* results,
          std::size_t capacity) noexcept {
    if (!g_host || !g_host->natives.invoke || !g_host->natives.on_script_thread()) return false;
    return g_host->natives.invoke(hash, args, count, results, capacity);
}

} // namespace pv

Handler find_handler(std::uint64_t hash) noexcept {
    if (!g_host || !g_host->natives.exists) return nullptr;
    return g_host->natives.exists(hash) ? &present : nullptr;
}

bool initialize() { return true; }
bool shutdown() { return true; }
bool ready() noexcept { return g_ready.load(std::memory_order_acquire); }
std::uintptr_t game_image_base() { return g_host ? g_host->title_base : 0; }

std::size_t handler_count() noexcept {
    return g_host && g_host->natives_ext.count ? g_host->natives_ext.count(g_host->natives_ext.ctx) : 0;
}

std::wstring status() { return ready() ? L"PengVIn native runtime ready." : L"PengVIn native runtime starting."; }

bool queue(std::function<void()> callback, bool) {
    if (!callback || !ready()) return false;
    std::lock_guard lock(g_queue_mutex);
    g_queue.push_back(std::move(callback));
    return true;
}

} // namespace native_invoker
