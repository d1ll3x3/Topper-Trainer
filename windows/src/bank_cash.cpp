// How to pay a character's inventory through the game's own transaction code, and where each function is in the title
// 1.0.2.1, was worked out by other trainers and is used here with their credit:
//   Kerosene (ACDevkit and contributors, MIT): the wallet and BuckMe code this file follows, including the byte checks;
//   KillianG/gta6-mod-sdk and VISE (MIT): the inventory walk and the item and bucket hashes;
//   realKarasu's and Storm's BuckMe work in Kerosene: the slot search and the change records.
// Nothing here runs until a menu row calls it, and every call into the title is under PV_TRY and preceded by a check
// that the code is the code these addresses were taken from.
#include "bank_cash.hpp"

#include "native_invoker.hpp"
#include "process_memory.hpp"
#if defined(__linux__)
#include "pv_guard.hpp"          // PengVIn: a CPU fault in a guarded block is caught by PV_TRY
#define BC_TRY PV_TRY
#define BC_CATCH else
#else
#include <windows.h>             // Windows (larp, vodka): structured exception handling
#define BC_TRY __try
#define BC_CATCH __except(EXCEPTION_EXECUTE_HANDLER)
#endif

#include <cstddef>
#include <cstring>

namespace bank_cash {
namespace {
constexpr std::uint32_t kImageSize = 0x0B06D000u;
constexpr std::uint32_t kBuild = 0x6AF783D4u;       // PE timestamp of title 1.0.2.1
constexpr std::uint32_t kMoneyItem = 0x7C407083u;   // joaat("currency_cash")
constexpr std::uint32_t kBankBucket = 0x545AA73Au;  // the bank's currency definition (0xA1768710 is the stash)
constexpr std::uint32_t kPayReason = 0xBC9403C8u;   // the reason the game files a cash credit under
constexpr std::uint64_t kInfoRva = 0x0AB56E38, kPedHandleOff = 0x9C, kEntityFromHandleRva = 0x050AB0D0;
constexpr std::uint64_t kBankRva = 0x00B7C910, kStashRva = 0x00B7C990, kCashRva = 0x00B7C9E0, kTotalRva = 0x00B7CA30;
constexpr std::uint64_t kHudRva = 0x00B7CA60;
constexpr std::uint64_t kReadyRva = 0x00129270, kCurrencyDefRva = 0x03338D40, kNoTransactionRva = 0x0AB3CD80;
constexpr std::uint64_t kQueryOff = 0x198;
constexpr std::uint64_t kNewTransactionRva = 0x02EC2410, kFindSlotsRva = 0x008F8C70, kMakeChangeRva = 0x02EBA520;
constexpr std::uint64_t kAddChangeRva = 0x015A4F20, kFreeChangeRva = 0x00BFE920, kCommitRva = 0x00DAABA0;
constexpr std::uint64_t kFreeRva = 0x04D9C130, kNoItemIdRva = 0x0ABB6900, kTxChangesOff = 0x16C;
constexpr std::uint32_t kSlotSize = 0x38;

struct Sig { std::uint32_t rva; std::uint8_t bytes[12]; };
constexpr Sig kSigs[] = {
    {std::uint32_t(kHudRva), {0x48, 0x83, 0xEC, 0x48, 0x48, 0x8D, 0x44, 0x24, 0x40, 0x4C, 0x8D, 0x5C}},
    {std::uint32_t(kBankRva), {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x1D, 0xA5, 0xFD, 0x09, 0x48}},
    {std::uint32_t(kStashRva), {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x9D, 0xA4, 0xFD, 0x09, 0x48}},
    {std::uint32_t(kCashRva), {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0x4D, 0xA4, 0xFD, 0x09, 0x48}},
    {std::uint32_t(kTotalRva), {0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0xFD, 0xA3, 0xFD, 0x09, 0x48}},
    {std::uint32_t(kReadyRva), {0x48, 0x89, 0xD0, 0x48, 0x85, 0xD2, 0x74, 0x0A, 0x89, 0xCA, 0x48, 0x89}},
    {std::uint32_t(kCurrencyDefRva), {0x56, 0x48, 0x8B, 0x05, 0x58, 0xE8, 0x87, 0x07, 0x48, 0x85, 0xC0, 0x74}},
    {std::uint32_t(kEntityFromHandleRva), {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x17, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0}},
    {std::uint32_t(kNewTransactionRva), {0x48, 0x83, 0xEC, 0x28, 0x89, 0xD0, 0x48, 0x8D, 0x54, 0x24, 0x27, 0x44}},
    {std::uint32_t(kFindSlotsRva), {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81}},
    {std::uint32_t(kMakeChangeRva), {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x48}},
    {std::uint32_t(kAddChangeRva), {0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x81, 0xEC, 0x18, 0x02, 0x00, 0x00}},
    {std::uint32_t(kFreeChangeRva), {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48}},
    {std::uint32_t(kCommitRva), {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xD6, 0x49, 0x8B}},
    {std::uint32_t(kFreeRva), {0xE9, 0x1B, 0x00, 0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC}},
};

struct alignas(16) SlotList {
    std::uint32_t capacity, count;
    std::uint8_t* data;
    std::uint8_t own[4 * kSlotSize];
};
static_assert(offsetof(SlotList, data) == 0x08 && offsetof(SlotList, own) == 0x10);

using BalanceFn = std::int64_t (TITLE_ABI *)();
using HudFn = void (TITLE_ABI *)(std::int64_t, std::int64_t, std::int64_t, std::int64_t);
using EntityFn = std::uint64_t (TITLE_ABI *)(std::uint32_t);
using ReadyFn = std::uint32_t (TITLE_ABI *)(std::uint32_t, std::uint64_t);
using CurrencyDefFn = void* (TITLE_ABI *)(std::uint32_t);
using NewTransactionFn = std::uint64_t (TITLE_ABI *)(std::uint64_t, std::uint32_t, std::uint8_t, std::uint32_t);
using FindSlotsFn = std::uint8_t (TITLE_ABI *)(std::uint64_t, std::uint32_t, std::int64_t, SlotList*, void*, void*);
using MakeChangeFn = void (TITLE_ABI *)(void*, std::uint32_t, std::int64_t, const std::uint8_t*, std::uint32_t, std::uint8_t,
                                        std::uint32_t, const std::uint8_t*, std::uint64_t, std::uint8_t);
using AddChangeFn = void (TITLE_ABI *)(std::uint64_t, void*, std::uint8_t);
using FreeChangeFn = void (TITLE_ABI *)(void*);
using CommitFn = void (TITLE_ABI *)(std::uint64_t, std::uint32_t*, std::uint64_t*);
using FreeFn = void (TITLE_ABI *)(void*);
using DeleteTransactionFn = void (TITLE_ABI *)(std::uint64_t, std::uint32_t);

int g_state = 0;   // 0 not checked, 1 usable, -1 not usable
bool g_faulted = false;

template<class T> bool peek(std::uintptr_t at, T& value) noexcept {
    return at && !process_memory::read(at, {reinterpret_cast<char*>(&value), sizeof(value)});
}

bool check() noexcept {
    if (g_faulted) return false;
    if (g_state) return g_state > 0;
    g_state = -1;
    const auto base = native_invoker::game_image_base();
    std::uint32_t pe{}, stamp{}, size{};
    if (!base || !peek(base + 0x3C, pe) || pe < 0x40 || pe > 0x1000 || !peek(base + pe + 8, stamp) ||
        !peek(base + pe + 0x18 + 0x38, size)) return false;
    if (stamp != kBuild || size != kImageSize) return false;
    for (const auto& sig : kSigs) {
        std::uint8_t now[12]{};
        if (!peek(base + sig.rva, now) || std::memcmp(now, sig.bytes, 12) != 0) return false;
    }
    g_state = 1;
    return true;
}

// The local player's inventory entity: the object the game's own balance getters read.
bool guarded_inventory(std::uint64_t& inventory) noexcept {
    const auto base = native_invoker::game_image_base();
    inventory = 0;
    BC_TRY {
        const auto info = *reinterpret_cast<const std::uint64_t*>(base + kInfoRva);
        if (!info) return false;
        const auto handle = *reinterpret_cast<const std::uint32_t*>(info + kPedHandleOff);
        if (!handle) return false;
        inventory = reinterpret_cast<EntityFn>(base + kEntityFromHandleRva)(handle);
        return inventory != 0;
    } BC_CATCH {
        inventory = 0;
        return false;
    }
}

bool guarded_balance(std::uint64_t rva, std::int64_t& out) noexcept {
    BC_TRY {
        out = reinterpret_cast<BalanceFn>(native_invoker::game_image_base() + rva)();
        return true;
    } BC_CATCH {
        return false;
    }
}
}  // namespace

bool available() noexcept { return check(); }

bool balance(std::int64_t& value) noexcept { return check() && guarded_balance(kBankRva, value); }

bool balances(std::int64_t out[4]) noexcept {
    return check() && guarded_balance(kCashRva, out[0]) && guarded_balance(kBankRva, out[1]) &&
        guarded_balance(kStashRva, out[2]) && guarded_balance(kTotalRva, out[3]);
}

bool post_wallet_hud() noexcept {
    if (!check()) return false;
    std::int64_t cash{}, bank{}, stash{}, total{};
    if (!guarded_balance(kCashRva, cash) || !guarded_balance(kBankRva, bank) || !guarded_balance(kStashRva, stash) ||
        !guarded_balance(kTotalRva, total)) return false;
    BC_TRY {
        reinterpret_cast<HudFn>(native_invoker::game_image_base() + kHudRva)(total, cash, stash, bank);
        return true;
    } BC_CATCH {
        return false;
    }
}

int pay(std::int64_t amount, std::int64_t& fits) noexcept {
    fits = 0;
    if (amount < 1 || !check()) return 3;
    std::uint64_t inventory = 0;
    if (!guarded_inventory(inventory)) return 1;
    std::uint32_t id{};
    std::uint64_t storage{}, query{};
    if (!peek(inventory + 0x0C, id) || !peek(inventory + 0x10, storage) || !peek(inventory + kQueryOff, query) || !query) return 1;
    const auto base = native_invoker::game_image_base();
    // Plain data only past this point: a jump out of the guarded block does not run destructors.
    SlotList slots;
    alignas(16) std::uint8_t change[0x200];
    alignas(16) std::uint8_t item_id[16];
    volatile std::int64_t paid = 0;
    int result = 3;
    BC_TRY {
        if (!reinterpret_cast<ReadyFn>(base + kReadyRva)(id, storage)) { result = 1; goto done; }
        {
            void* definition = reinterpret_cast<CurrencyDefFn>(base + kCurrencyDefRva)(kBankBucket);
            if (!definition) { result = 2; goto done; }
            const auto none = *reinterpret_cast<const std::uint32_t*>(base + kNoTransactionRva);
            std::uint32_t transaction = none;
            std::uint64_t tx = reinterpret_cast<NewTransactionFn>(base + kNewTransactionRva)(query, kPayReason, 0, 0);
            if (!tx) { result = 2; goto done; }
            slots.capacity = 4;
            slots.count = 0;
            slots.data = slots.own;
            const bool found = reinterpret_cast<FindSlotsFn>(base + kFindSlotsRva)(query, kMoneyItem, amount, &slots, definition, nullptr) != 0;
            for (std::uint32_t k = 0; found && slots.data && k < slots.count && k < 64; ++k) {
                const std::uint8_t* slot = slots.data + k * kSlotSize;
                const auto slot_id = *reinterpret_cast<const std::uint32_t*>(slot + 0x30);
                const auto part = *reinterpret_cast<const std::int64_t*>(slot + 0x20);
                if (!slot_id || !*reinterpret_cast<const std::uint64_t*>(slot) ||
                    !*reinterpret_cast<const std::uint64_t*>(slot + 8) || part <= 0) continue;
                std::memset(change, 0, sizeof(change));
                std::memcpy(item_id, reinterpret_cast<const void*>(base + kNoItemIdRva), 16);
                reinterpret_cast<MakeChangeFn>(base + kMakeChangeRva)(change, kMoneyItem, part, slot, slot_id, 0, kPayReason, item_id, 0, 1);
                reinterpret_cast<AddChangeFn>(base + kAddChangeRva)(tx, change, 0);
                reinterpret_cast<FreeChangeFn>(base + kFreeChangeRva)(change);
                paid = paid + part;
            }
            if (*reinterpret_cast<const std::uint32_t*>(tx + kTxChangesOff))
                reinterpret_cast<CommitFn>(base + kCommitRva)(query, &transaction, &tx);
            else
                (*reinterpret_cast<DeleteTransactionFn**>(tx))[3](tx, 1);
            if (slots.data && slots.data != slots.own) reinterpret_cast<FreeFn>(base + kFreeRva)(slots.data);
            if (transaction != none) result = 0;
            else result = found && slots.count && !paid ? 4 : 2;
        }
    done:;
    } BC_CATCH {
        g_faulted = true;
        result = 3;
    }
    fits = paid;
    return result;
}
}  // namespace bank_cash
