#include "hooks.h"

#include <cstring>
#include <vector>

#include "log.h"

namespace phx {

namespace {

constexpr std::uint16_t kThumbSvc = 0xDF00, kThumbNop = 0x46C0 /* mov r8, r8 */, kThumbBxLr = 0x4770;
constexpr std::size_t kMaxHooks = 256;  // a Thumb svc holds an 8-bit number

std::vector<Hook>& registry() {
    static std::vector<Hook> hooks;
    return hooks;
}

std::vector<Hook*>& applied() {
    static std::vector<Hook*> by_number;
    return by_number;
}

const GuestLibrary* g_hooked = nullptr;

std::uint16_t r16(gaddr a) { std::uint16_t v; std::memcpy(&v, g_base + a, 2); return v; }
void w16(gaddr a, std::uint16_t v) { std::memcpy(g_base + a, &v, 2); }

}  // namespace

HookRegistrar::HookRegistrar(std::initializer_list<Hook> hooks) {
    registry().insert(registry().end(), hooks.begin(), hooks.end());
}

gaddr thumb_call_target(gaddr at) {
    std::uint32_t hw1 = r16(at), hw2 = r16(at + 2);
    if ((hw1 & 0xF800) != 0xF000 || (hw2 & 0xC000) != 0xC000) return 0;
    std::uint32_t s = (hw1 >> 10) & 1, j1 = (hw2 >> 13) & 1, j2 = (hw2 >> 11) & 1;
    std::uint32_t i1 = ~(j1 ^ s) & 1, i2 = ~(j2 ^ s) & 1;
    std::uint32_t imm = (s << 24) | (i1 << 23) | (i2 << 22) | ((hw1 & 0x3FF) << 12) | ((hw2 & 0x7FF) << 1);
    std::int32_t offset = static_cast<std::int32_t>(imm << 7) >> 7;  // sign-extend 25 bits
    bool blx = (hw2 & 0x1000) == 0;  // blx switches to ARM code
    if (blx) return ((at + 4) & ~3u) + static_cast<std::uint32_t>(offset);
    return (at + 4 + static_cast<std::uint32_t>(offset)) | 1;
}

const GuestLibrary& hooked_library() {
    if (!g_hooked) fatal("a hook ran before install_hooks");
    return *g_hooked;
}

int install_hooks(const GuestLibrary& lib) {
    g_hooked = &lib;
    int done = 0;
    for (Hook& h : registry()) {
        gaddr fn = lib.symbol(h.function);
        if (!fn || !(fn & 1)) {
            log(Level::Warn, "hook not applied: %s is %s (%s)", h.function, fn ? "not Thumb code" : "missing", h.why);
            continue;
        }
        if (applied().size() == kMaxHooks) fatal("more than %zu hooks", kMaxHooks);
        auto k = static_cast<std::uint16_t>(applied().size());
        gaddr at = (fn & ~1u) + h.offset;
        if (h.callee) {
            gaddr want = lib.symbol(h.callee);
            gaddr got = thumb_call_target(at);
            // A Thumb bl keeps the Thumb bit; a blx to ARM code has none. Compare the addresses only.
            if (!want || !got || (got & ~1u) != (want & ~1u)) {
                log(Level::Warn, "hook not applied: %s+%#x does not call %s (%s)", h.function, h.offset, h.callee,
                    h.why);
                continue;
            }
            h.callee_addr = got;
            w16(at, kThumbSvc | k);
            w16(at + 2, kThumbNop);
        } else {
            w16(at, kThumbSvc | k);
            w16(at + 2, kThumbBxLr);
        }
        h.site = at;
        applied().push_back(&h);
        done++;
    }
    log(Level::Info, "%d of %zu hooks applied", done, registry().size());
    return done;
}

bool run_hook(Call& c) {
    gaddr at = c.r[15] - 2;  // after a Thumb svc the pc is already past it
    if (at < kImageBase || at >= kImageEnd || c.index >= applied().size()) return false;
    Hook& h = *applied()[c.index];
    if (h.site != at) return false;
    h.handler(c, h);
    return true;
}

}  // namespace phx
