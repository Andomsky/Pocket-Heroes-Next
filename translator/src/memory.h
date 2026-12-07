// Guest memory: the game's whole 32-bit address space lives in one 4 GiB host reservation, so a guest
// address is an offset from g_base and guest pointers can be handed to host functions after adding g_base.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace phx {

using gaddr = std::uint32_t;

// Layout of the guest address space.
constexpr gaddr kLowStart = 0x00010000;   // import stubs and the runtime's own guest data
constexpr gaddr kLowEnd = 0x01000000;
constexpr gaddr kImageBase = 0x40000000;  // libgame.so
constexpr gaddr kImageEnd = 0x48000000;
constexpr gaddr kHeapStart = 0x50000000;  // malloc, mmap, thread stacks
constexpr gaddr kHeapEnd = 0xF0000000;
constexpr gaddr kHelperPage = 0xFFFF0000; // Linux "kuser helpers" that armeabi code calls for atomics

extern std::uint8_t* g_base;

void memory_init();

inline void* g2h(gaddr a) { return g_base + a; }
template <class T>
inline T* gp(gaddr a) { return reinterpret_cast<T*>(g_base + a); }
inline gaddr h2g(const void* p) {
    return static_cast<gaddr>(static_cast<const std::uint8_t*>(p) - g_base);
}
inline bool is_guest(const void* p) {
    auto u = reinterpret_cast<std::uintptr_t>(p), b = reinterpret_cast<std::uintptr_t>(g_base);
    return u >= b && u - b < (std::uint64_t{1} << 32);
}
inline std::uint32_t r32(gaddr a) { std::uint32_t v; std::memcpy(&v, g_base + a, 4); return v; }
inline void w32(gaddr a, std::uint32_t v) { std::memcpy(g_base + a, &v, 4); }
inline const char* gstr(gaddr a) { return a ? reinterpret_cast<const char*>(g_base + a) : nullptr; }

// The game's heap. Blocks are 8-byte aligned, as the ARM EABI requires.
gaddr galloc(std::size_t size);
gaddr gcalloc(std::size_t n, std::size_t size);
gaddr grealloc(gaddr p, std::size_t size);
void gfree(gaddr p);
std::size_t gsize(gaddr p);
gaddr gstrdup(const char* s);

// Page-aligned spans for mmap and thread stacks.
gaddr gpages(std::size_t bytes);
void gpages_free(gaddr p, std::size_t bytes);

// Permanent runtime data in the low region (stubs, tables); never freed.
gaddr lowalloc(std::size_t size, std::size_t align = 8);

}  // namespace phx
