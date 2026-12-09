// Host implementations of the functions and data libgame.so imports, and the guest stubs that reach them.
#pragma once

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <tuple>
#include <type_traits>

#include "cpu.h"
#include "memory.h"

namespace phx {

using Handler = void (*)(Call&);

struct ImportDef {
    const char* name;
    Handler fn;
};

struct DataDef {
    const char* name;
    gaddr (*make)();  // allocates and fills the guest object on first use
};

// Each HLE source file registers its functions with a static Registrar.
struct Registrar {
    Registrar(std::initializer_list<ImportDef> functions, std::initializer_list<DataDef> data = {});
};

// Guest address of the stub for an imported function; unknown names get a stub that stops with a clear
// message when called. Thread-safe.
gaddr import_function(const char* name);
// Guest address of an imported data object, or 0 when unknown.
gaddr import_data(const char* name);
bool has_import(const char* name);
const char* import_name(std::uint32_t index);

// Dispatches an import SVC (called by the CPU core).
void dispatch_import(Call& c);
// The caller of the import being handled and return addresses on the guest stack, for crash reports.
void guest_where(char* out, unsigned size);
void guest_where_at(gaddr lr, gaddr sp, char* out, unsigned size);

// ---- automatic wrappers --------------------------------------------------------------------------------
// wrap<&f> turns a host function into a handler: integers and floats are read per AAPCS, pointer arguments
// are guest addresses, pointer results must point into guest memory. Host `long` and `size_t` are 64-bit
// but the guest's are 32-bit, so they are read and returned as 32-bit values.

template <class T>
T fetch(Call& c) {
    if constexpr (std::is_pointer_v<T>) {
        gaddr a = c.u32();
        return a ? reinterpret_cast<T>(g2h(a)) : nullptr;
    } else if constexpr (std::is_same_v<T, float>) {
        return c.f32();
    } else if constexpr (std::is_same_v<T, double>) {
        return c.f64();
    } else if constexpr (std::is_same_v<T, long long> || std::is_same_v<T, unsigned long long>) {
        return static_cast<T>(c.u64());
    } else if constexpr (std::is_integral_v<T> || std::is_enum_v<T>) {
        if constexpr (std::is_signed_v<T>) return static_cast<T>(static_cast<std::int32_t>(c.u32()));
        else return static_cast<T>(c.u32());
    } else {
        static_assert(sizeof(T) == 0, "argument type needs a hand-written handler");
    }
}

template <class T>
void give(Call& c, T v) {
    if constexpr (std::is_pointer_v<T>) {
        c.ret(v ? h2g(v) : 0);
    } else if constexpr (std::is_same_v<T, float>) {
        c.retf(v);
    } else if constexpr (std::is_same_v<T, double>) {
        c.retd(v);
    } else if constexpr (std::is_same_v<T, long long> || std::is_same_v<T, unsigned long long>) {
        c.ret64(static_cast<std::uint64_t>(v));
    } else {
        c.ret(static_cast<std::uint32_t>(v));
    }
}

template <class F>
struct Wrap;

template <class R, class... A>
struct Wrap<R (*)(A...)> {
    template <R (*F)(A...)>
    static void call(Call& c) {
        std::tuple<A...> args{fetch<A>(c)...};  // braced init: arguments are read left to right
        if constexpr (std::is_void_v<R>) std::apply(F, args);
        else give<R>(c, std::apply(F, args));
    }
};

template <class R, class... A>
struct Wrap<R (*)(A...) noexcept> : Wrap<R (*)(A...)> {
    template <R (*F)(A...) noexcept>
    static void call(Call& c) {
        std::tuple<A...> args{fetch<A>(c)...};
        if constexpr (std::is_void_v<R>) std::apply(F, args);
        else give<R>(c, std::apply(F, args));
    }
};

template <auto F>
constexpr Handler wrap = &Wrap<decltype(F)>::template call<F>;

}  // namespace phx
