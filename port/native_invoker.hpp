#pragma once
// The trainer's native_invoker, over PengVIn's mod host. Same interface as the Windows build's
// (src/native_invoker.hpp): the feature code does not change. Natives run through
// host->natives.invoke and only on the title's script thread; queue() runs a callback there.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>

// Functions of the title are Win64 code; on Linux a call through a pointer to one needs ms_abi.
#define TITLE_ABI __attribute__((ms_abi))

namespace native_invoker {

struct alignas(16) scrGuid {
    std::uint64_t Low{};
    std::uint64_t High{};

    [[nodiscard]] bool IsValid() const noexcept { return Low != 0 || High != 0; }
    [[nodiscard]] explicit operator bool() const noexcept { return IsValid(); }
    [[nodiscard]] bool operator==(const scrGuid&) const noexcept = default;
};
static_assert(sizeof(scrGuid) == 16 && alignof(scrGuid) == 16);

using Entity = scrGuid;
using Ped = scrGuid;

class CallContext;
using Handler = void (*)(CallContext*);
// Not callable: only its presence answers "does the title have this native".
Handler find_handler(std::uint64_t hash) noexcept;

bool initialize();
bool shutdown();
[[nodiscard]] bool ready() noexcept;
[[nodiscard]] std::uintptr_t game_image_base();
[[nodiscard]] std::size_t handler_count() noexcept;
[[nodiscard]] std::wstring status();
bool queue(std::function<void()> callback, bool log = true);

namespace pv {
void attach(const struct pengvin_host_api* host) noexcept;
void mark_ready() noexcept;
void drain();  // Script thread: run what queue() collected.
bool call(std::uint64_t hash, const std::uint64_t* args, std::size_t count, std::uint64_t* results,
          std::size_t capacity) noexcept;

struct Cells {
    static constexpr std::size_t capacity = 32;
    std::uint64_t cell[capacity]{};
    std::size_t count{};

    template<typename T>
    void push(T value) noexcept {
        using Value = std::decay_t<T>;
        static_assert(sizeof(Value) <= 16);
        constexpr auto slots = (sizeof(Value) + 7) / 8;
        if (count + slots > capacity) return;
        if constexpr (slots > 1) {
            std::memcpy(&cell[count], &value, sizeof(value));
            count += slots;
        } else if constexpr (std::is_same_v<Value, bool>) {
            cell[count++] = value ? 1 : 0;
        } else {
            std::uint64_t slot = 0;
            std::memcpy(&slot, &value, sizeof(value));
            cell[count++] = slot;
        }
    }
};
} // namespace pv

template<typename Return, typename... Arguments>
Return invoke(std::uint64_t hash, Arguments&&... arguments) noexcept {
    pv::Cells in;
    (in.push(std::forward<Arguments>(arguments)), ...);
    alignas(16) std::uint64_t out[16]{};
    const bool done = pv::call(hash, in.cell, in.count, out, 16);
    if constexpr (std::is_void_v<Return>) {
        (void)done;
        return;
    } else if constexpr (std::is_same_v<Return, bool>) {
        return done && (out[0] & 0xff) != 0;
    } else {
        static_assert(sizeof(Return) <= 16);
        Return value{};
        if (done) std::memcpy(&value, out, sizeof(value));
        return value;
    }
}

} // namespace native_invoker
