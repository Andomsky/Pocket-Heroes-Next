// Declarations shared between the HLE (host implementation) files.
#pragma once

#include <cstdint>
#include <cstdio>

#include "../memory.h"

namespace phx {

// C++ exception unwinding needs the game's .ARM.exidx table.
void set_unwind_table(gaddr lib_start, gaddr lib_end, gaddr exidx, std::uint32_t count);

// Guest FILE* <-> host FILE*.
FILE* host_file(gaddr f);
gaddr guest_file(FILE* f);  // registers f; returns its new guest handle

// Copies a host string into a per-thread, per-slot guest buffer (for functions returning static strings).
gaddr thread_string(int slot, const char* s);

}  // namespace phx
