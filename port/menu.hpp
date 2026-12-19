#pragma once
// The in-game menu: F9 (or L3 + R3 on a pad) opens it; keyboard, mouse and gamepad navigate it.
#include "pengvin_mod.h"

namespace menu {
// Registers the input callbacks and the overlay; call from pengvin_mod_entry.
void install(const pengvin_host_api_t* host, pengvin_mod_callbacks_t* callbacks);
// Script thread, once per frame: keeps the title's input blocked while the menu is open.
void tick();
[[nodiscard]] bool is_open() noexcept;
// Text shown on the menu's last line (the trainer's status messages).
void set_status(const char* text);
} // namespace menu
