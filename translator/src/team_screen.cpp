// Team screen (UITeamLayer): a hero dragged into the party lands where the screen itself puts it.
//
// The game's own bug, seen on wide screens: entering the screen, showHeros places the party's heroes from
// the party board sprite (UITeamLayer+0x118), which init puts next to the Back button:
//     x = board.x + HERO_OFFSET_F·scale + slot·HERO_OFFSET_X·scale,  y = board.y.
// A hero dragged in from the reserve (select) and the arrow over the slot while dragging
// (showPositionArrowInSelected) start instead from UIResolution::scalePoint(HERO_TEAM), which scales x and
// y apart (scaleX, scaleY) while the board moves with the Back button. On a screen of the design's shape
// both agree; on a 20:9 phone the dragged hero sits off its slot until the screen is opened again.
// These hooks give select and the arrow the base point showHeros uses. Engine facts:
// docs/research/engine-reference.md, "Интерфейс".
#include <cstdint>
#include <cstring>

#include "cpu.h"
#include "hooks.h"
#include "log.h"

namespace phx {

namespace {

constexpr std::uint32_t kPartyBoard = 0x118;  // UITeamLayer: the party board sprite (UIResource::HERO_TEAM_BG)
constexpr std::uint32_t kGetPosition = 0x50;  // CCNode vtable: const CCPoint& getPosition()

float as_float(std::uint32_t v) {
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}
std::uint32_t bits(float f) {
    std::uint32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}

gaddr sym(const char* name) {
    gaddr a = hooked_library().symbol(name);
    if (!a) fatal("team screen: %s is missing from the game", name);
    return a;
}

// In place of "bl UIResolution::scalePoint(out, &HERO_TEAM)"; r4 holds the UITeamLayer in both functions.
void party_base(Call& c, const Hook& h) {
    gaddr out = c.r[0];
    gaddr layer = c.r[4];
    gaddr board = layer ? r32(layer + kPartyBoard) : 0;
    if (!board) {  // no board yet: what the game did
        c.ret(static_cast<std::uint32_t>(call_guest(h.callee_addr, {out, c.r[1]})));
        return;
    }
    gaddr pos = static_cast<gaddr>(call_guest(r32(r32(board) + kGetPosition), {board}));
    float scale = as_float(static_cast<std::uint32_t>(call_guest(sym("_ZN12UIResolution8getScaleEv"), {})));
    float offset = as_float(r32(sym("_ZN12UICoordinate13HERO_OFFSET_FE")));
    w32(out, bits(as_float(r32(pos)) + offset * scale));
    w32(out + 4, r32(pos + 4));
    c.ret(out);
}

#define SCALE_POINT "_ZN12UIResolution10scalePointERKN7cocos2d7CCPointE"
const HookRegistrar g_hooks({
    {"_ZN11UITeamLayer6selectEi", 0xae, SCALE_POINT, party_base, "team screen: dragged hero in its slot"},
    {"_ZN11UITeamLayer27showPositionArrowInSelectedEi", 0x52, SCALE_POINT, party_base,
     "team screen: slot arrow over its slot"},
});

}  // namespace

}  // namespace phx
