#pragma once

// Claude Opus 5.5 (CGBJ-082): a watch over one of the title's range allocators, the one whose free list loops in
// the hang of VIctory-xmem issue #57 (a title worker spinning at +0x2626877 in its first-fit search, or at +0xad5241
// in its free, until the title's watchdog ends the game). Its nodes are 20 bytes with 16-bit links; every caller
// takes the title's lock at +0x76b8e70 first.
//
// The watch checks, on each allocation and free, that the calling thread holds that lock, and that the free list
// still ends at its sentinel; it logs the first call that leaves the list broken, with its caller. When the list
// is already broken it does not let the title walk it: an allocation fails (the caller then makes do without the
// range) and a free is skipped (the range is leaked), so the game goes on instead of hanging.

#include <cstdint>

namespace alloc_guard {

bool install(std::uintptr_t image_base); // After MinHook is initialized.
void shutdown();                          // Before MinHook is uninitialized.

} // namespace alloc_guard
