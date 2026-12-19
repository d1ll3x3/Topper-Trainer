// A fault guard for the trainer's calls into the title's own code.
//
// The Windows trainer wraps those calls in __try/__except. On Linux a bad pointer is a SIGSEGV, which would take the whole
// game down, so __try is mapped (windows.h) to PV_TRY: it arms a sigsetjmp point for this thread, and a CPU fault raised
// by this mod, the C/C++ runtime or the title's code while the guard is armed jumps back to it instead of crashing.
// Every other fault goes on to PengVIn's own handler untouched.
//
//   PV_TRY { ...guarded... } else { ...ran into a fault... }
//
// Like SEH, a jump out skips destructors: no objects that own memory inside a guarded block.
#pragma once

#include <csetjmp>
#include <cstdint>

struct PvGuard {
    sigjmp_buf state;
    PvGuard* previous;
    volatile bool armed = false;
    PvGuard() noexcept;
    ~PvGuard() noexcept;
};

#define PV_TRY if (PvGuard pvGuard; sigsetjmp(pvGuard.state, 0) == 0 && (pvGuard.armed = true))

namespace pv_guard {
// The title's image, whose code a guarded block may call. Installs the handler the first time.
void install(std::uintptr_t title_base, std::uintptr_t title_size);
void remove();
// How many faults a guard has caught (for the log).
unsigned long caught() noexcept;
}
