#include "process_memory.hpp"

#include "native_invoker.hpp"
#include "pengvin_mod.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstring>
#include <limits>

namespace process_memory {
namespace {
const pengvin_host_api_t* g_host = nullptr;
}

void attach(const pengvin_host_api_t* host) { g_host = host; }

std::optional<Pattern> parse_pattern(std::string_view text) {
    Pattern pattern;
    const auto is_space = [](char value) { return std::isspace(static_cast<unsigned char>(value)) != 0; };
    while (!text.empty()) {
        const auto first = std::find_if_not(text.begin(), text.end(), is_space);
        text.remove_prefix(first - text.begin());
        if (text.empty()) break;
        const auto token_end = std::find_if(text.begin(), text.end(), is_space);
        const auto token = text.substr(0, token_end - text.begin());
        if (token.size() != 2 || pattern.size() == max_pattern_size) return std::nullopt;
        int byte = -1;
        if (token != "??") {
            unsigned value{};
            const auto parsed = std::from_chars(token.data(), token.data() + token.size(), value, 16);
            if (parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size()) return std::nullopt;
            byte = static_cast<int>(value);
        }
        pattern.push_back(byte);
        text.remove_prefix(token.size());
    }
    if (pattern.empty()) return std::nullopt;
    return pattern;
}

Matches find_matches(std::span<const std::uint8_t> data, const Pattern& pattern) {
    Matches matches;
    if (pattern.empty() || data.size() < pattern.size()) return matches;
    const auto limit = data.size() - pattern.size() + 1;
    for (std::size_t offset = 0; offset < limit; ++offset) {
        const auto* candidate = data.data() + offset;
        const auto mismatched = std::mismatch(pattern.begin(), pattern.end(), candidate,
            [](int expected, std::uint8_t actual) { return expected < 0 || expected == actual; });
        if (mismatched.first == pattern.end()) {
            if (++matches.count == 2) break;
            matches.first = offset;
        }
    }
    return matches;
}

// The host reads and writes guarded: a bad address answers false instead of faulting the title.
const char* read(std::uintptr_t address, std::span<char> bytes) noexcept {
    if (!g_host || !address || bytes.empty()) return "memory range is not readable";
    return g_host->memory.read(address, reinterpret_cast<std::uint8_t*>(bytes.data()), bytes.size())
        ? nullptr : "memory range is not readable";
}

const char* write(std::uintptr_t address, std::span<const char> bytes) noexcept {
    if (!g_host || !address || bytes.empty()) return "memory range is not writable data";
    return g_host->memory.write(address, reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size())
        ? nullptr : "memory range is not writable data";
}

const char* find_pattern(std::string_view, std::string_view, const Pattern&, const std::atomic<bool>&,
                         std::uintptr_t&) {
    return "pattern search is not offered in the PengVIn build";
}

} // namespace process_memory
