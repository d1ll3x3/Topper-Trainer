// BuckMe: paying money into the story character's bank account through the game's own transaction code.
//
// The wallet holds at most $20,000, so larger sums go to the bank, where the game books them as a real deposit.
#pragma once

#include <cstdint>

namespace bank_cash {
// This is the game build the addresses are for, and every function used starts with the bytes recorded for it.
bool available() noexcept;
// The balance as the game's own getter reports it; false if it cannot be read.
bool balance(std::int64_t& value) noexcept;
// Pay `amount` into the account: 0 taken, 1 inventory not ready, 2 refused, 3 fault, 4 account full.
// `fits` is how much of it the account has room for.
int pay(std::int64_t amount, std::int64_t& fits) noexcept;
// The game's four getters: cash, bank, stash, total (for the log).
bool balances(std::int64_t out[4]) noexcept;
// The wallet's own getter and the HUD's "wallet updated" message, so a changed balance shows at once.
bool post_wallet_hud() noexcept;
}
