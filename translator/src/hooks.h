// Hooks: host code that runs in place of chosen pieces of the game's code.
//
// install_hooks() overwrites game code in guest memory with a Thumb "svc #k" before any of it runs; the JIT
// translates code only when it first runs, so it never sees the original. Core::CallSVC tells these SVCs
// from import stubs by where they are (import stubs live in low memory, the game in the image) and runs
// the k-th hook's handler on the registers as they are at that point.
//
// Two kinds:
//  - call hook: the 4-byte Thumb "bl/blx callee" at an offset in a function becomes "svc #k; nop". The
//    handler reads the call's arguments with Call, may call the callee itself (call_guest(h.callee_addr,
//    ...)), and leaves the result in r0/r1; the game carries on after the call.
//  - entry hook: the first 4 bytes of a Thumb function become "svc #k; bx lr": the handler replaces the
//    whole function and leaves its result in r0/r1.
// Every hook checks the code it overwrites. If it differs (another build of the library), the hook is not
// applied and a warning is logged: the game then runs unchanged instead of broken.
#pragma once

#include <cstdint>
#include <initializer_list>

#include "cpu.h"
#include "loader.h"

namespace phx {

struct Hook;
using HookHandler = void (*)(Call& c, const Hook& h);

struct Hook {
    const char* function;    // mangled symbol of the function the hook is in (call hook) or replaces (entry)
    std::uint32_t offset;    // call hook: offset of the bl/blx from the function's start; entry hook: 0
    const char* callee;      // call hook: mangled symbol the bl/blx must call; entry hook: nullptr
    HookHandler handler;
    const char* why;
    gaddr site = 0;          // filled in by install_hooks: where the svc is
    gaddr callee_addr = 0;   // filled in by install_hooks: the callee (Thumb bit set for a Thumb callee)
};

// Each source file with hooks registers them with a static HookRegistrar.
struct HookRegistrar {
    HookRegistrar(std::initializer_list<Hook> hooks);
};

// Applies every registered hook to the loaded game. Call after load_library, before run_constructors.
// Returns how many were applied.
int install_hooks(const GuestLibrary& lib);

// The library install_hooks patched, for handlers that call other functions of the game by name.
const GuestLibrary& hooked_library();

// For Core::CallSVC: runs the hook whose "svc #k" sits just before the guest pc. False if there is none.
bool run_hook(Call& c);

// Decodes the Thumb "bl/blx" at `at`; returns its target (Thumb bit set for bl) or 0 if it is not one.
gaddr thumb_call_target(gaddr at);

}  // namespace phx
