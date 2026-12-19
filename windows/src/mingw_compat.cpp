// Definiciones que MinGW no aporta y que el codigo usa como intrinsics de MSVC.
#if !defined(_MSC_VER)
extern "C" void* _ReturnAddress(void);

__attribute__((noinline)) extern "C" void* _ReturnAddress(void) {
    return __builtin_return_address(0);
}
#endif
