// Loads a 32-bit ARM shared library (libgame.so) into guest memory and links it to the host imports.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "memory.h"

namespace phx {

struct GuestLibrary {
    gaddr base = 0;
    gaddr end = 0;
    gaddr exidx = 0;            // .ARM.exidx, for C++ exception unwinding
    std::uint32_t exidx_count = 0;
    std::vector<gaddr> init_array;
    std::vector<std::string> missing;  // imports without a host implementation (stub stops when called)

    gaddr symbol(const char* name) const;  // exported symbol address (Thumb bit kept), 0 if absent

    gaddr symtab = 0, strtab = 0, hash = 0;
};

// Maps the file, applies relocations, resolves imports. Does not run constructors.
GuestLibrary load_library(const std::vector<std::uint8_t>& file, gaddr base);
// "libgame+0x35bc0a (_ZN11AndroidUtil15verifySignatureEv+0x5e)" for an address in the last loaded library.
void describe_guest(gaddr a, char* out, unsigned size);

// Runs DT_INIT_ARRAY in order.
void run_constructors(const GuestLibrary& lib);

}  // namespace phx
