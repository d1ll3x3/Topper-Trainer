#include "pv_guard.hpp"

#include <csignal>
#include <initializer_list>
#include <cerrno>
#include <cstring>
#include <dlfcn.h>
#include <link.h>
#include <ucontext.h>

namespace {
thread_local PvGuard* volatile g_scope __attribute__((tls_model("initial-exec"))) = nullptr;

struct Range { std::uintptr_t lo, hi; };
constexpr int kMaxRanges = 32;
Range g_code[kMaxRanges];
int g_code_count = 0;
std::uintptr_t g_title_lo = 0, g_title_hi = 0;
struct sigaction g_previous[2];   // SIGSEGV, SIGBUS
bool g_installed = false;
volatile unsigned long g_caught = 0;

int slot(int sig) { return sig == SIGSEGV ? 0 : 1; }

[[noreturn]] __attribute__((force_align_arg_pointer, noinline)) void resume() {
    siglongjmp(g_scope->state, 1);
}

bool in_code(std::uintptr_t pc) {
    if (pc >= g_title_lo && pc < g_title_hi) return true;
    for (int i = 0; i < g_code_count; ++i)
        if (pc >= g_code[i].lo && pc < g_code[i].hi) return true;
    return false;
}

// Only a fault of ours: raised by the CPU, at code this mod, the runtime or the title owns, and not a write fault the host's
// write watch may be handling.
bool takes(int sig, const siginfo_t* info, const ucontext_t* uc) {
    if (info->si_code <= 0) return false;
    const auto pc = static_cast<std::uintptr_t>(uc->uc_mcontext.gregs[REG_RIP]);
    if (!in_code(pc)) return false;
    const bool write = (uc->uc_mcontext.gregs[REG_ERR] & 2) != 0;
    if (sig == SIGSEGV && info->si_code == SEGV_ACCERR && write) return false;
    if (sig == SIGBUS && info->si_code == BUS_ADRERR && write) return false;
    return true;
}

void chain(int sig, siginfo_t* info, void* ucontext) {
    const struct sigaction& old = g_previous[slot(sig)];
    if (old.sa_flags & SA_SIGINFO) {
        if (old.sa_sigaction) { old.sa_sigaction(sig, info, ucontext); return; }
    } else if (old.sa_handler != SIG_DFL && old.sa_handler != SIG_IGN && old.sa_handler) {
        old.sa_handler(sig);
        return;
    }
    // Nothing before us: the default action, which the fault meets again on return.
    struct sigaction dfl {};
    dfl.sa_handler = SIG_DFL;
    sigaction(sig, &dfl, nullptr);
    if (!info || info->si_code <= 0) raise(sig);
}

void on_fault(int sig, siginfo_t* info, void* ucontext) {
    const int saved = errno;
    auto* uc = static_cast<ucontext_t*>(ucontext);
    PvGuard* guard = g_scope;
    if (guard && guard->armed && info && uc && takes(sig, info, uc)) {
        guard->armed = false;
        ++g_caught;
        uc->uc_mcontext.gregs[REG_RIP] = static_cast<greg_t>(reinterpret_cast<std::uintptr_t>(&resume));
        errno = saved;
        return;
    }
    chain(sig, info, ucontext);
    errno = saved;
}

int collect(struct dl_phdr_info* info, size_t, void* self) {
    const char* name = info->dlpi_name ? info->dlpi_name : "";
    bool mine = false;
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const auto& ph = info->dlpi_phdr[i];
        const std::uintptr_t lo = info->dlpi_addr + ph.p_vaddr;
        if (ph.p_type == PT_LOAD && reinterpret_cast<std::uintptr_t>(self) >= lo &&
            reinterpret_cast<std::uintptr_t>(self) < lo + ph.p_memsz)
            mine = true;
    }
    const bool runtime = std::strstr(name, "/libc.so") || std::strstr(name, "/libstdc++.so") ||
                         std::strstr(name, "/libm.so") || std::strstr(name, "/libgcc_s.so");
    if (!mine && !runtime) return 0;
    for (int i = 0; i < info->dlpi_phnum && g_code_count < kMaxRanges; ++i) {
        const auto& ph = info->dlpi_phdr[i];
        if (ph.p_type == PT_LOAD && (ph.p_flags & PF_X)) {
            const std::uintptr_t lo = info->dlpi_addr + ph.p_vaddr;
            g_code[g_code_count++] = {lo, lo + ph.p_memsz};
        }
    }
    return 0;
}
}  // namespace

PvGuard::PvGuard() noexcept : previous(g_scope) { g_scope = this; }
PvGuard::~PvGuard() noexcept {
    armed = false;
    g_scope = previous;
}

namespace pv_guard {
void install(std::uintptr_t title_base, std::uintptr_t title_size) {
    if (g_installed) return;
    g_title_lo = title_base;
    g_title_hi = title_base + title_size;
    g_code_count = 0;
    dl_iterate_phdr(collect, reinterpret_cast<void*>(&install));
    struct sigaction action {};
    action.sa_sigaction = on_fault;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_SIGINFO | SA_NODEFER | SA_ONSTACK;
    if (sigaction(SIGSEGV, &action, &g_previous[0]) != 0) return;
    if (sigaction(SIGBUS, &action, &g_previous[1]) != 0) {
        sigaction(SIGSEGV, &g_previous[0], nullptr);
        return;
    }
    g_installed = true;
}

void remove() {
    if (!g_installed) return;
    // Put ours back only if it is still the one in front; otherwise someone chained after us and we stay in the chain.
    for (int sig : {SIGSEGV, SIGBUS}) {
        struct sigaction now {};
        sigaction(sig, nullptr, &now);
        if (now.sa_sigaction == on_fault) sigaction(sig, &g_previous[slot(sig)], nullptr);
    }
    g_installed = false;
}

unsigned long caught() noexcept { return g_caught; }
}  // namespace pv_guard
