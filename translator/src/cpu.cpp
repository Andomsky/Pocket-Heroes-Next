#include "cpu.h"

#include <atomic>
#include <cstring>
#include <mutex>
#include <string>

#include <dynarmic/interface/A32/a32.h>
#include <dynarmic/interface/A32/config.h>

#include "hooks.h"
#include "imports.h"
#include "loader.h"
#include "log.h"

namespace phx {

namespace {

constexpr std::uint32_t kSvc = 0xEF000000;
constexpr std::uint32_t kBxLr = 0xE12FFF1E;
constexpr std::size_t kStackSize = 2 << 20;
constexpr std::uint32_t kCpsrUser = 0x10, kCpsrThumb = 0x20, kCpsrC = 1u << 29;

gaddr g_return_stub = 0;
std::atomic<std::uint32_t> g_next_thread_id{1};

bool readable(gaddr a) {
    return (a >= kLowStart && a < kLowEnd) || (a >= kImageBase && a < kImageEnd) ||
           (a >= kHeapStart && a < kHeapEnd) || a >= kHelperPage;
}

}  // namespace

class Core final : public Dynarmic::A32::UserCallbacks {
public:
    explicit Core(GuestThread& t) : thread(t) {
        Dynarmic::A32::UserConfig cfg;
        cfg.callbacks = this;
        cfg.fastmem_pointer = reinterpret_cast<std::uintptr_t>(g_base);
        cfg.recompile_on_fastmem_failure = true;
        cfg.enable_cycle_counting = false;
        cfg.code_cache_size = 64 << 20;
        jit = std::make_unique<Dynarmic::A32::Jit>(cfg);
    }

    GuestThread& thread;
    std::unique_ptr<Dynarmic::A32::Jit> jit;
    bool returned = false;

    std::uint8_t MemoryRead8(std::uint32_t a) override { check(a, 1); return g_base[a]; }
    std::uint16_t MemoryRead16(std::uint32_t a) override { check(a, 2); std::uint16_t v; std::memcpy(&v, g_base + a, 2); return v; }
    std::uint32_t MemoryRead32(std::uint32_t a) override { check(a, 4); return r32(a); }
    std::uint64_t MemoryRead64(std::uint32_t a) override { check(a, 8); std::uint64_t v; std::memcpy(&v, g_base + a, 8); return v; }
    void MemoryWrite8(std::uint32_t a, std::uint8_t v) override { check(a, 1, true); g_base[a] = v; }
    void MemoryWrite16(std::uint32_t a, std::uint16_t v) override { check(a, 2, true); std::memcpy(g_base + a, &v, 2); }
    void MemoryWrite32(std::uint32_t a, std::uint32_t v) override { check(a, 4, true); w32(a, v); }
    void MemoryWrite64(std::uint32_t a, std::uint64_t v) override { check(a, 8, true); std::memcpy(g_base + a, &v, 8); }

    std::optional<std::uint32_t> MemoryReadCode(std::uint32_t a) override {
        if (!readable(a)) return std::nullopt;
        return r32(a);
    }

    bool MemoryWriteExclusive8(std::uint32_t a, std::uint8_t v, std::uint8_t e) override { return cas(a, v, e); }
    bool MemoryWriteExclusive16(std::uint32_t a, std::uint16_t v, std::uint16_t e) override { return cas(a, v, e); }
    bool MemoryWriteExclusive32(std::uint32_t a, std::uint32_t v, std::uint32_t e) override { return cas(a, v, e); }
    bool MemoryWriteExclusive64(std::uint32_t a, std::uint64_t v, std::uint64_t e) override { return cas(a, v, e); }

    void InterpreterFallback(std::uint32_t pc, std::size_t n) override {
        fatal("guest code at %08x needs the interpreter (%zu instructions)", pc, n);
    }

    void CallSVC(std::uint32_t swi) override;

    void ExceptionRaised(std::uint32_t pc, Dynarmic::A32::Exception e) override {
        using E = Dynarmic::A32::Exception;
        switch (e) {
        case E::Yield: case E::WaitForEvent: case E::WaitForInterrupt: case E::SendEvent:
        case E::SendEventLocal: case E::PreloadData: case E::PreloadDataWithIntentToWrite:
        case E::PreloadInstruction:
            return;  // hints: carry on with the next instruction
        default:
            fatal("guest exception %d at %s", static_cast<int>(e), report(pc).c_str());
        }
    }

    void AddTicks(std::uint64_t) override {}
    std::uint64_t GetTicksRemaining() override { return 0; }

private:
    void check(std::uint32_t a, unsigned size, bool write = false) {
        if (!readable(a) || !readable(a + size - 1)) {
            fatal("guest %s of %u bytes at %08x, %s", write ? "write" : "read", size, a, report(jit->Regs()[15]).c_str());
        }
    }

    // For crash reports: where the guest was, its registers and the return addresses on its stack.
    std::string report(std::uint32_t pc) {
        const auto& r = jit->Regs();
        char buf[3072], where[160];
        describe_guest(pc, where, sizeof where);
        int n = std::snprintf(buf, sizeof buf, "pc %s\n", where);
        for (int i = 0; i < 16 && n > 0 && static_cast<unsigned>(n) < sizeof buf; i++) {
            n += std::snprintf(buf + n, sizeof buf - n, "r%d=%08x%s", i, r[i], i % 4 == 3 ? "\n" : " ");
        }
        if (n > 0 && static_cast<unsigned>(n) < sizeof buf) guest_where_at(r[14], r[13], buf + n, sizeof buf - n);
        return buf;
    }
    template <class T>
    static bool cas(std::uint32_t a, T v, T expected) {
        return __atomic_compare_exchange_n(reinterpret_cast<T*>(g_base + a), &expected, v, false,
                                           __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    }
};

GuestThread::~GuestThread() {
    if (stack) gpages_free(stack, stack_size);
    // errno and the TLS area stay: other threads may still hold their addresses briefly.
}

GuestThread& self() {
    thread_local std::unique_ptr<GuestThread> t;
    if (!t) {
        t = std::make_unique<GuestThread>();
        t->id = g_next_thread_id++;
        t->stack_size = kStackSize;
        t->stack = gpages(kStackSize);
        t->stack_top = t->stack + static_cast<gaddr>(kStackSize);
        t->errno_addr = gcalloc(1, 4);
        t->tls_area = gcalloc(64, 4);
    }
    return *t;
}

Dynarmic::A32::Jit& current_jit() {
    GuestThread& t = self();
    if (!t.current) fatal("no guest code is running on this thread");
    return *t.current->jit;
}

void Core::CallSVC(std::uint32_t swi) {
    auto& r = jit->Regs();
    switch (swi) {
    case kSvcReturn:
        returned = true;
        jit->HaltExecution();
        return;
    case kSvcKuserCmpxchg: {
        // r0 = old value, r1 = new value, r2 = address; r0 = 0 and C set on success.
        std::uint32_t expected = r[0];
        bool ok = __atomic_compare_exchange_n(gp<std::uint32_t>(r[2]), &expected, r[1], false,
                                              __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
        r[0] = ok ? 0 : 1;
        jit->SetCpsr(ok ? (jit->Cpsr() | kCpsrC) : (jit->Cpsr() & ~kCpsrC));
        return;
    }
    case kSvcKuserCmpxchg64: {
        // r0 = address of old value, r1 = address of new value, r2 = address.
        std::uint64_t expected, desired;
        std::memcpy(&expected, g_base + r[0], 8);
        std::memcpy(&desired, g_base + r[1], 8);
        bool ok = __atomic_compare_exchange_n(gp<std::uint64_t>(r[2]), &expected, desired, false,
                                              __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
        r[0] = ok ? 0 : 1;
        jit->SetCpsr(ok ? (jit->Cpsr() | kCpsrC) : (jit->Cpsr() & ~kCpsrC));
        return;
    }
    case kSvcKuserBarrier:
        std::atomic_thread_fence(std::memory_order_seq_cst);
        return;
    case kSvcKuserGetTls:
        r[0] = thread.tls_area;
        return;
    default: {
        Call c{r, *jit, swi};
        // An svc in the game's own code is a hook (hooks.h); import stubs live in low memory.
        if (r[15] >= kImageBase && r[15] < kImageEnd) {
            if (!run_hook(c)) fatal("svc #%u in the game's code is not a hook: %s", swi, report(r[15] - 2).c_str());
            if (thread.exiting) jit->HaltExecution();
            return;
        }
        dispatch_import(c);
        if (thread.exiting) jit->HaltExecution();
        return;
    }
    }
}

std::uint64_t call_guest(gaddr fn, const std::uint32_t* args, std::size_t n) {
    GuestThread& t = self();
    if (static_cast<std::size_t>(t.depth) == t.cores.size()) t.cores.push_back(std::make_unique<Core>(t));
    Core& core = *t.cores[t.depth];
    auto& jit = *core.jit;

    // Nested calls run below the caller's stack pointer: ARM has no red zone.
    gaddr sp = t.depth == 0 ? t.stack_top : t.current->jit->Regs()[13];
    sp &= ~7u;
    if (n > 4) {
        sp -= static_cast<gaddr>((n - 4) * 4);
        sp &= ~7u;
        for (std::size_t i = 4; i < n; i++) w32(sp + static_cast<gaddr>((i - 4) * 4), args[i]);
    }
    auto& r = jit.Regs();
    r.fill(0);
    for (std::size_t i = 0; i < n && i < 4; i++) r[i] = args[i];
    r[13] = sp;
    r[14] = g_return_stub;
    r[15] = fn & ~1u;
    jit.SetCpsr(kCpsrUser | ((fn & 1) ? kCpsrThumb : 0));

    Core* outer = t.current;
    t.current = &core;
    t.depth++;
    core.returned = false;
    while (!core.returned && !t.exiting) {
        jit.Run();
        jit.ClearHalt(static_cast<Dynarmic::HaltReason>(~0u));
    }
    t.depth--;
    t.current = outer;
    return r[0] | (std::uint64_t{r[1]} << 32);
}

void cpu_init() {
    g_return_stub = lowalloc(8, 8);
    w32(g_return_stub, kSvc | kSvcReturn);
    w32(g_return_stub + 4, kBxLr);
    // Linux kuser helpers: fixed addresses at the top of the address space that armeabi code calls.
    auto helper = [](gaddr at, std::uint32_t svc) {
        w32(at, kSvc | svc);
        w32(at + 4, kBxLr);
    };
    helper(0xFFFF0FA0, kSvcKuserBarrier);
    helper(0xFFFF0FC0, kSvcKuserCmpxchg);
    helper(0xFFFF0FE0, kSvcKuserGetTls);
    helper(0xFFFF0F60, kSvcKuserCmpxchg64);
    w32(0xFFFF0FFC, 5);  // __kuser_helper_version: all helpers above are present
}

gaddr return_stub() { return g_return_stub; }

std::uint32_t Call::u32() {
    if (ncrn < 4) return r[ncrn++];
    std::uint32_t v = r32(r[13] + nsaa);
    nsaa += 4;
    return v;
}

std::uint64_t Call::u64() {
    if (ncrn < 4) {
        ncrn = (ncrn + 1) & ~1;  // even register pair
        if (ncrn < 4) {
            std::uint64_t v = r[ncrn] | (std::uint64_t{r[ncrn + 1]} << 32);
            ncrn += 2;
            return v;
        }
    }
    ncrn = 4;
    nsaa = (nsaa + 7) & ~7u;
    std::uint64_t v = r32(r[13] + nsaa) | (std::uint64_t{r32(r[13] + nsaa + 4)} << 32);
    nsaa += 8;
    return v;
}

float Call::f32() {
    std::uint32_t v = u32();
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

double Call::f64() {
    std::uint64_t v = u64();
    double d;
    std::memcpy(&d, &v, 8);
    return d;
}

void Call::retf(float v) {
    std::uint32_t u;
    std::memcpy(&u, &v, 4);
    ret(u);
}

void Call::retd(double v) {
    std::uint64_t u;
    std::memcpy(&u, &v, 8);
    ret64(u);
}

}  // namespace phx
