// Running guest (32-bit ARM) code on dynarmic and calling host code from it.
//
// Guest code reaches the host through import stubs ("svc #n; bx lr"): the SVC hands control to the n-th
// import handler, which reads its arguments with Call (soft-float AAPCS: r0-r3, then the stack) and leaves
// the result in r0/r1. The host calls guest functions with call_guest(); calls may nest (guest -> host ->
// guest), each nesting level running on its own Jit, because a Jit cannot be re-entered.
#pragma once

#include <array>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <vector>

#include "memory.h"

namespace Dynarmic::A32 {
class Jit;
}

namespace phx {

class Core;

constexpr int kMaxTlsKeys = 128;

// Per host thread state of the guest. Created the first time a host thread runs guest code.
struct GuestThread {
    std::uint32_t id = 0;
    gaddr stack = 0, stack_top = 0;
    std::size_t stack_size = 0;
    gaddr errno_addr = 0;
    gaddr tls_area = 0;  // what __kuser_get_tls returns
    std::array<std::uint32_t, kMaxTlsKeys> keys{};
    std::vector<std::unique_ptr<Core>> cores;
    int depth = 0;
    Core* current = nullptr;
    bool exiting = false;  // pthread_exit was called
    std::uint32_t exit_value = 0;

    ~GuestThread();
};

GuestThread& self();
Dynarmic::A32::Jit& current_jit();

// Arguments of an import call, read in AAPCS order; also where the result goes.
struct Call {
    std::array<std::uint32_t, 16>& r;
    Dynarmic::A32::Jit& jit;
    std::uint32_t index;
    int ncrn = 0;            // next core register
    std::uint32_t nsaa = 0;  // next stacked argument, as an offset from sp

    std::uint32_t u32();
    std::uint64_t u64();
    std::int32_t i32() { return static_cast<std::int32_t>(u32()); }
    std::int64_t i64() { return static_cast<std::int64_t>(u64()); }
    float f32();
    double f64();
    gaddr ptr() { return u32(); }
    const char* str() { return gstr(u32()); }
    template <class T>
    T* p() { gaddr a = u32(); return a ? gp<T>(a) : nullptr; }

    void ret(std::uint32_t v) { r[0] = v; }
    void ret64(std::uint64_t v) { r[0] = static_cast<std::uint32_t>(v); r[1] = static_cast<std::uint32_t>(v >> 32); }
    void retf(float v);
    void retd(double v);
    gaddr sp() const { return r[13]; }
    gaddr lr() const { return r[14]; }
};

// Variadic arguments behind a guest va_list (a pointer to the next argument), same reading rules as Call.
struct VaList {
    gaddr ap;
    std::uint32_t u32() { std::uint32_t v = r32(ap); ap += 4; return v; }
    std::uint64_t u64() {
        ap = (ap + 7) & ~7u;
        std::uint64_t v = r32(ap) | (std::uint64_t{r32(ap + 4)} << 32);
        ap += 8;
        return v;
    }
};

// Calls a guest function with 32-bit argument words already laid out per AAPCS (64-bit values as two
// words, aligned to an even word). Returns r0 | r1 << 32.
std::uint64_t call_guest(gaddr fn, const std::uint32_t* args, std::size_t n);
inline std::uint64_t call_guest(gaddr fn, std::initializer_list<std::uint32_t> args) {
    return call_guest(fn, args.begin(), args.size());
}

// Special SVC numbers used by the runtime's own stubs.
enum : std::uint32_t {
    kSvcReturn = 0xFFF000,  // a host -> guest call is finished
    kSvcKuserCmpxchg,
    kSvcKuserBarrier,
    kSvcKuserGetTls,
    kSvcKuserCmpxchg64,
};

void cpu_init();      // writes the return stub and the kuser helper page
gaddr return_stub();  // the address host -> guest calls return to

}  // namespace phx
