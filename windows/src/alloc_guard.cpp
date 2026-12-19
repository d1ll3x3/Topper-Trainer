#include "alloc_guard.hpp"

#include "logger.hpp"

#include <windows.h>
#include <MinHook.h>
#include <intrin.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <vector>
#include <cstring>
#include <string>

namespace alloc_guard {
namespace {

// Scarlett 1.0.2.1 (build 1794606036), RVAs in game_scarlett_master.exe.
constexpr std::uintptr_t kAllocFront = 0x2626830; // bool (u16 node, u32 size): first fit from the free list's head
constexpr std::uintptr_t kAllocBack = 0x2626930;  // bool (u16 node, u32 size): first fit from its tail
constexpr std::uintptr_t kFree = 0x0ad5100;       // void (u16 node)
constexpr std::uintptr_t kNodes = 0x908f020;      // node array: 20 bytes each
constexpr std::uintptr_t kCount = 0x908f01c;      // u32 nodes in use
constexpr std::uintptr_t kBoundary = 0x908f02e;   // u16 first index of the free-range nodes
constexpr std::uintptr_t kHead = 0x908f030;       // u16 head of the free list
constexpr std::uintptr_t kSentinel = 0x908f032;   // u16 its end
constexpr std::uintptr_t kLock = 0x76b8e70;       // the title's lock around every call: u64 {owner << 32 | count}

constexpr unsigned char kAllocBytes[]{0x56, 0x48, 0x83, 0xEC, 0x20, 0x0F, 0xB7, 0x05};
constexpr unsigned char kFreeBytes[]{0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53};

// Node: +0/+2 address-order links, +4/+6 free-list next/prev, +8 offset, +0xc size, +0x10/+0x11 flags.
struct Node {
    std::uint16_t prev, next, free_next, free_prev;
    std::uint32_t offset, size;
    std::uint8_t flags[4];
};
static_assert(sizeof(Node) == 20);

using Alloc = bool (*)(std::uint32_t node, std::uint32_t size);
using Free = void (*)(std::uint32_t node);

std::uintptr_t g_base{};
Alloc g_alloc_front{};
Alloc g_alloc_back{};
Free g_free{};
std::atomic<int> g_active{};
std::atomic<bool> g_installed{};
std::atomic<bool> g_broken{};
std::atomic<unsigned> g_unlocked_reports{};
std::atomic<unsigned long long> g_calls{}, g_refused{}, g_longest{};
std::atomic<unsigned long long> g_last_summary{};

template<class T> T at(std::uintptr_t rva) { return *reinterpret_cast<volatile T*>(g_base + rva); }

const char* caller_text(void* address, char (&buffer)[64]) {
    const auto value = reinterpret_cast<std::uintptr_t>(address);
    if (value >= g_base && value < g_base + 0x0B06D000)
        std::snprintf(buffer, sizeof(buffer), "title+0x%llx", static_cast<unsigned long long>(value - g_base));
    else
        std::snprintf(buffer, sizeof(buffer), "0x%llx", static_cast<unsigned long long>(value));
    return buffer;
}

// Walks the free list both ways. False when a walk does not reach its end within the node count (a loop) or
// leaves the array.
bool list_ok(std::string* why) {
    const auto* nodes = at<Node*>(kNodes);
    const std::uint32_t count = at<std::uint32_t>(kCount);
    const std::uint16_t head = at<std::uint16_t>(kHead), sentinel = at<std::uint16_t>(kSentinel);
    if (!nodes || count < 2 || head >= count || sentinel >= count) return true; // not set up yet
    std::uint32_t steps = 0;
    for (std::uint16_t i = nodes[head].free_next; i != sentinel; i = nodes[i].free_next) {
        if (i >= count || ++steps > count) {
            if (why) {
                char text[160];
                std::snprintf(text, sizeof(text), "forward walk: node %u after %u steps (count %u, head %u, sentinel %u)",
                    i, steps, count, head, sentinel);
                *why = text;
            }
            return false;
        }
    }
    unsigned long long longest = g_longest.load();
    while (steps > longest && !g_longest.compare_exchange_weak(longest, steps)) {}
    steps = 0;
    for (std::uint16_t i = nodes[sentinel].free_prev; i != head; i = nodes[i].free_prev) {
        if (i >= count || ++steps > count) {
            if (why) {
                char text[160];
                std::snprintf(text, sizeof(text), "backward walk: node %u after %u steps (count %u, head %u, sentinel %u)",
                    i, steps, count, head, sentinel);
                *why = text;
            }
            return false;
        }
    }
    return true;
}

void describe_loop() {
    // The first nodes of the forward walk, for whoever reads the log next.
    const auto* nodes = at<Node*>(kNodes);
    const std::uint32_t count = at<std::uint32_t>(kCount);
    const std::uint16_t head = at<std::uint16_t>(kHead);
    std::string text = "alloc_guard: free list from the head:";
    std::uint16_t i = nodes[head].free_next;
    for (int n = 0; n < 24 && i < count; ++n, i = nodes[i].free_next) {
        char item[96];
        std::snprintf(item, sizeof(item), " [%u: next %u prev %u off %u size %u]", i, nodes[i].free_next,
            nodes[i].free_prev, nodes[i].offset, nodes[i].size);
        text += item;
    }
    gta6master_log::write(text);
}

// Rebuilds the free list from the nodes that hold free ranges (index past the boundary, in the address list,
// size > 0), in address order as the title keeps it, between its head and sentinel. Refused when two of those
// ranges overlap. Only the free-list links (+4/+6) are written. Caller holds the title's lock.
bool repair() {
    auto* nodes = at<Node*>(kNodes);
    const std::uint32_t count = at<std::uint32_t>(kCount);
    const std::uint16_t boundary = at<std::uint16_t>(kBoundary);
    const std::uint16_t head = at<std::uint16_t>(kHead), sentinel = at<std::uint16_t>(kSentinel);
    if (!nodes || boundary >= count || head >= count || sentinel >= count) return false;
    std::vector<std::uint16_t> free;
    for (std::uint32_t i = boundary; i < count; ++i) {
        if (i == head || i == sentinel || nodes[i].size == 0 || nodes[i].prev == 0xFFFF) continue;
        free.push_back(static_cast<std::uint16_t>(i));
    }
    std::sort(free.begin(), free.end(), [&](auto a, auto b) { return nodes[a].offset < nodes[b].offset; });
    for (std::size_t k = 1; k < free.size(); ++k) {
        const auto& before = nodes[free[k - 1]];
        if (static_cast<std::uint64_t>(before.offset) + before.size > nodes[free[k]].offset) {
            gta6master_log::write("alloc_guard: repair refused: free ranges of nodes " + std::to_string(free[k - 1]) +
                " and " + std::to_string(free[k]) + " overlap.");
            return false;
        }
    }
    std::uint16_t previous = head;
    for (const auto i : free) {
        nodes[previous].free_next = i;
        nodes[i].free_prev = previous;
        previous = i;
    }
    nodes[previous].free_next = sentinel;
    nodes[sentinel].free_prev = previous;
    std::string why;
    const bool ok = list_ok(&why);
    gta6master_log::write("alloc_guard: free list rebuilt from " + std::to_string(free.size()) + " free ranges: " +
        (ok ? std::string("sound again") : "still broken: " + why) + ".");
    return ok;
}

std::atomic<unsigned> g_repairs{};

// After a break: try to rebuild (a few times at most); false leaves the list for refusal.
bool recover() {
    if (g_repairs.fetch_add(1) >= 8) return false;
    return repair();
}

void check_lock(const char* op, void* caller) {
    const auto word = at<std::uint64_t>(kLock);
    const auto owner = static_cast<std::uint32_t>(word >> 32);
    const auto me = GetCurrentThreadId();
    if (owner == me) return;
    if (g_unlocked_reports.fetch_add(1) >= 20) return;
    char where[64];
    gta6master_log::write(std::string("alloc_guard: ") + op + " called without the title's lock: thread " +
        std::to_string(me) + ", lock owner " + std::to_string(owner) + ", caller " + caller_text(caller, where));
}

void report_break(const char* op, std::uint32_t node, std::uint32_t size, void* caller, const std::string& why) {
    char where[64];
    gta6master_log::write(std::string("alloc_guard: the free list broke during ") + op + "(node " +
        std::to_string(node) + ", size " + std::to_string(size) + ") from " + caller_text(caller, where) +
        " on thread " + std::to_string(GetCurrentThreadId()) + ": " + why +
        ". Rebuilding it; if that fails, allocations from it fail and frees are skipped, instead of a hang.");
    describe_loop();
}

void summary() {
    const auto now = GetTickCount64();
    auto last = g_last_summary.load();
    if (now - last < 120000 || !g_last_summary.compare_exchange_strong(last, now)) return;
    gta6master_log::write("alloc_guard: " + std::to_string(g_calls.load()) + " calls, longest free list " +
        std::to_string(g_longest.load()) + ", refused " + std::to_string(g_refused.load()) +
        (g_broken.load() ? ", list BROKEN" : ", list sound"));
}

struct Active {
    Active() { g_active.fetch_add(1, std::memory_order_acq_rel); }
    ~Active() { g_active.fetch_sub(1, std::memory_order_acq_rel); }
};

bool guarded_alloc(Alloc original, const char* op, std::uint32_t node, std::uint32_t size, void* caller) {
    Active active;
    g_calls.fetch_add(1, std::memory_order_relaxed);
    check_lock(op, caller);
    std::string why;
    if (g_broken.load()) {
        g_refused.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    if (!list_ok(&why)) {
        report_break(op, node, size, caller, "found broken before the call: " + why);
        if (!recover()) {
            g_broken.store(true);
            g_refused.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
    }
    const bool result = original(node, size);
    if (!list_ok(&why)) {
        report_break(op, node, size, caller, why);
        if (!recover()) g_broken.store(true);
    }
    summary();
    return result;
}

bool alloc_front(std::uint32_t node, std::uint32_t size) {
    return guarded_alloc(g_alloc_front, "alloc_front", node, size, _ReturnAddress());
}
bool alloc_back(std::uint32_t node, std::uint32_t size) {
    return guarded_alloc(g_alloc_back, "alloc_back", node, size, _ReturnAddress());
}

void free_node(std::uint32_t node) {
    Active active;
    g_calls.fetch_add(1, std::memory_order_relaxed);
    void* caller = _ReturnAddress();
    check_lock("free", caller);
    std::string why;
    if (g_broken.load()) {
        g_refused.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    if (!list_ok(&why)) {
        report_break("free", node, 0, caller, "found broken before the call: " + why);
        if (!recover()) {
            g_broken.store(true);
            g_refused.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    }
    g_free(node);
    if (!list_ok(&why)) {
        report_break("free", node, 0, caller, why);
        if (!recover()) g_broken.store(true);
    }
}

bool matches(std::uintptr_t rva, const unsigned char* bytes, std::size_t size) {
    return std::memcmp(reinterpret_cast<const void*>(g_base + rva), bytes, size) == 0;
}

} // namespace

bool install(std::uintptr_t image_base) {
    if (g_installed.load() || !image_base) return false;
    char off[4]{};
    if (GetEnvironmentVariableA("GTA6MASTER_ALLOC_GUARD", off, sizeof(off)) && off[0] == '0') {
        gta6master_log::write("alloc_guard: off (GTA6MASTER_ALLOC_GUARD=0).");
        return false;
    }
    g_base = image_base;
    if (!matches(kAllocFront, kAllocBytes, sizeof(kAllocBytes)) || !matches(kAllocBack, kAllocBytes, sizeof(kAllocBytes)) ||
        !matches(kFree, kFreeBytes, sizeof(kFreeBytes))) {
        gta6master_log::write("alloc_guard: the allocator's code is not as expected in this image; not installed.");
        return false;
    }
    const struct { std::uintptr_t rva; void* detour; void** original; } hooks[]{
        {kAllocFront, reinterpret_cast<void*>(&alloc_front), reinterpret_cast<void**>(&g_alloc_front)},
        {kAllocBack, reinterpret_cast<void*>(&alloc_back), reinterpret_cast<void**>(&g_alloc_back)},
        {kFree, reinterpret_cast<void*>(&free_node), reinterpret_cast<void**>(&g_free)},
    };
    for (const auto& hook : hooks) {
        if (MH_CreateHook(reinterpret_cast<void*>(g_base + hook.rva), hook.detour, hook.original) != MH_OK) {
            for (const auto& made : hooks) MH_RemoveHook(reinterpret_cast<void*>(g_base + made.rva));
            gta6master_log::write("alloc_guard: a hook could not be made; not installed.");
            return false;
        }
    }
    for (const auto& hook : hooks) MH_EnableHook(reinterpret_cast<void*>(g_base + hook.rva));
    g_installed.store(true);
    g_last_summary.store(GetTickCount64());
    std::string why;
    gta6master_log::write(std::string("alloc_guard: installed on the range allocator (issue #57); its free list is ") +
        (list_ok(&why) ? "sound" : "ALREADY BROKEN: " + why) + ".");
    return true;
}

void shutdown() {
    if (!g_installed.exchange(false)) return;
    for (const auto rva : {kAllocFront, kAllocBack, kFree}) MH_DisableHook(reinterpret_cast<void*>(g_base + rva));
    for (int i = 0; i < 200 && g_active.load() != 0; ++i) Sleep(5);
    for (const auto rva : {kAllocFront, kAllocBack, kFree}) MH_RemoveHook(reinterpret_cast<void*>(g_base + rva));
    gta6master_log::write("alloc_guard: removed after " + std::to_string(g_calls.load()) + " calls, " +
        std::to_string(g_refused.load()) + " refused.");
}

} // namespace alloc_guard
