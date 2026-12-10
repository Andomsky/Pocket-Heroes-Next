// Rollback of a hero's promotion ("Откат повышения"): the patch's own feature, built from the game's own
// screens by hooks (hooks.h). The engine facts and the plan behind every hook are in
// docs/research/hero-promotion.md; addresses below are of libgame.so 2.0.5.
//
// The flow mirrors the promotion's: on the last talent page of a promoted hero the promotion scroll is
// back, labelled "Undo"; it opens the promotion screen (UITransLayer) with only the base hero in the
// middle; its "Info" button opens a confirm window priced in crystals; confirming rolls the save data
// back and shows the weapon window, whose OK returns to the talent page.
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>

#include "cpu.h"
#include "hooks.h"
#include "imports.h"
#include "log.h"

namespace phx {

namespace {

constexpr int kPrice = 100;           // crystals, as the owner chose (promotion costs 40)
constexpr int kPromotionExp = 900;    // what handleHeroTransfer gives with increaseHeroExp
constexpr std::uint32_t kStatsHeroTransfer = 0x16;  // DataSourcesType the promotion pays with
constexpr std::uint32_t kTalentMasks = 41;          // UserDataType of the learned-talent masks
constexpr std::uint32_t kHeroExp = 37, kHeroLevel = 38;
constexpr int kMinLevel = 0;  // a new hero starts at level 0 in the save (the game shows it as 1)

// ---- texts -------------------------------------------------------------------------------------------
// tools/rollback_texts.py checks every text for glyphs in the font the game draws it with (DHBMFontType per
// language: 0 title, 1 button, 3 popup text).
struct Text {
    int font[5];
    const char* s[5];  // en, zh, ru, sk, de
};

const Text kScrollText = {{1, 1, 1, 1, 1}, {"Undo", "取消", "Откат", "Späť", "Zurück"}};
// zh: the title font has 27 glyphs only, so the zh title is drawn with the button font (TitleLabelHook).
const Text kScreenTitle = {{0, 1, 0, 0, 0}, {"Revert", "取消轉職", "Откатить", "Vrátiť", "Rückgängig"}};
const Text kPopupTitle = {{1, 1, 1, 1, 1}, {"Revert", "取消轉職", "Откат", "Vrátiť", "Rückgängig"}};
const Text kQuestion = {
    {3, 3, 3, 3, 3},
    {"Demote this hero? Talents learned after the promotion will be lost.",
     "確定要取消轉職嗎？轉職後學習的天賦將會消失。",
     "Желаете понизить героя? Таланты, изученные после повышения, пропадут.",
     "Vrátiť hrdinu späť? Talenty naučené po konverzii sa stratia.",
     "Diesen Helden zurückstufen? Nach dem Umwandeln erlernte Talente gehen verloren."}};
// de: the game's own popup_confirm ("OK"), as a German verb for "demote" is wider than the button.
const Text kConfirmButton = {{1, 1, 1, 1, 1}, {"Demote", "取消轉職", "Понизить", "Vrátiť", "OK"}};
const Text kWeaponText = {
    {3, 3, 3, 3, 3},
    {"The promoted weapon went to your bag; the starting weapon is equipped.",
     "武器已放入背包，已裝備原來的武器。",
     "Оружие повышения убрано в сумку, выдано стартовое оружие.",
     "Zbraň je v taške, štartovacia zbraň je použitá.",
     "Die Waffe liegt jetzt in der Tasche, die Startwaffe ist ausgerüstet."}};

// ---- calling the engine ------------------------------------------------------------------------------
gaddr sym(const char* name) {
    gaddr a = hooked_library().symbol(name);
    if (!a) fatal("rollback: %s is missing from the game", name);
    return a;
}

std::uint32_t call(const char* fn, std::initializer_list<std::uint32_t> args) {
    return static_cast<std::uint32_t>(call_guest(sym(fn), args));
}
std::uint32_t call(gaddr fn, std::initializer_list<std::uint32_t> args) {
    return static_cast<std::uint32_t>(call_guest(fn, args));
}
// A virtual call: the function at byte offset `off` of the object's vtable.
std::uint32_t vcall(gaddr obj, std::uint32_t off, std::initializer_list<std::uint32_t> rest) {
    std::uint32_t args[6] = {obj};
    std::size_t n = 1;
    for (std::uint32_t a : rest) args[n++] = a;
    return static_cast<std::uint32_t>(call_guest(r32(r32(obj) + off), args, n));
}
std::int32_t s32(std::uint32_t v) { return static_cast<std::int32_t>(v); }

gaddr udm() { return call("_ZN15UserDataManager11getInstanceEv", {}); }
gaddr gdm() { return call("_ZN15GameDataManager11getInstanceEv", {}); }
gaddr resources() { return call("_ZN15ResourceManager11getInstanceEv", {}); }

// Guest memory for out-parameters, freed when the scope ends.
struct Scratch {
    gaddr p;
    explicit Scratch(std::size_t n) : p(gcalloc(1, n)) {}
    ~Scratch() { gfree(p); }
    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;
};

// A guest std::string (the game's libstdc++ has copy-on-write strings: the object is a pointer to the
// characters, with [length, capacity, refcount] before them). The game may keep a copy, which shares the
// characters, so the destructor only drops this one reference, as std::string's own does.
class GuestString {
public:
    explicit GuestString(const std::string& s) {
        auto n = static_cast<std::uint32_t>(s.size());
        rep_ = galloc(12 + n + 1);
        w32(rep_, n);
        w32(rep_ + 4, n);
        w32(rep_ + 8, 0);  // one owner
        std::memcpy(g2h(rep_ + 12), s.c_str(), n + 1);
        obj_ = galloc(4);
        w32(obj_, rep_ + 12);
    }
    ~GuestString() {
        if (__atomic_fetch_sub(gp<std::int32_t>(rep_ + 8), 1, __ATOMIC_ACQ_REL) <= 0) gfree(rep_);
        gfree(obj_);
    }
    GuestString(const GuestString&) = delete;
    GuestString& operator=(const GuestString&) = delete;
    gaddr ref() const { return obj_; }  // as const std::string&

private:
    gaddr rep_, obj_;
};

// Our texts as guest C strings, made once: the game reads them while it builds a label.
gaddr cstr(const char* s) {
    static std::unordered_map<const char*, gaddr> made;
    auto it = made.find(s);
    if (it != made.end()) return it->second;
    return made[s] = gstrdup(s);
}

// Index into Text::s for the game's language (UserDataManager +0xc: 0 en, 1/5 zh, 2 ru, 3 sk, 4 de).
int lang() {
    switch (r32(udm() + 0xc)) {
    case 1: case 5: return 1;
    case 2: return 2;
    case 3: return 3;
    case 4: return 4;
    default: return 0;
    }
}
gaddr text(const Text& t) { return cstr(t.s[lang()]); }

// ---- save data ---------------------------------------------------------------------------------------
std::string key(gaddr prefix_string, int hero, const char* type_key, int n) {
    char buf[96];
    std::snprintf(buf, sizeof buf, "%s%d%s%d", gstr(r32(prefix_string)), hero, type_key, n);
    return buf;
}
std::string gear_key(int hero, int part) {
    return key(sym("_ZN15UserDataManager15HERO_PREFIX_KEYE"), hero,
               gstr(r32(sym("_ZN15UserDataManager13HERO_GEAR_KEYE"))), part);
}
std::string mask_key(int hero, int page) {
    return key(sym("_ZN15UserDataManager15HERO_PREFIX_KEYE"), hero,
               gstr(call("_ZN15UserDataManager6getKeyE12UserDataType", {udm(), kTalentMasks})), page);
}
int get_int(const std::string& k, int def) {
    GuestString s(k);
    return s32(call("_ZN7dhPrefs13getEncryptIntERKSsi", {s.ref(), static_cast<std::uint32_t>(def)}));
}
void set_int(const std::string& k, int v) {
    GuestString s(k);
    call("_ZN7dhPrefs13setEncryptIntERKSsi", {s.ref(), static_cast<std::uint32_t>(v)});
}

int hero_info(std::uint32_t type, int hero) {
    return s32(call("_ZN15UserDataManager11getHeroInfoE12UserDataTypei", {udm(), type, static_cast<std::uint32_t>(hero)}));
}
void set_hero_info(std::uint32_t type, int hero, int v) {
    call("_ZN15UserDataManager11setHeroInfoE12UserDataTypeii",
         {udm(), type, static_cast<std::uint32_t>(hero), static_cast<std::uint32_t>(v)});
}
int precursor(int hero) {
    return s32(call("_ZN15GameDataManager21getPrecursorHeroIndexEi", {gdm(), static_cast<std::uint32_t>(hero)}));
}
int level_cap(int level) {
    return s32(call("_ZN15GameDataManager15getHeroLevelCapEi", {gdm(), static_cast<std::uint32_t>(level)}));
}
int vocation(int hero) {
    return s32(call("_ZN15GameDataManager27getHeroVocationIndexByIndexEi", {gdm(), static_cast<std::uint32_t>(hero)}));
}
// The talent pages of a hero: GameDataManager +0x120 holds per hero a vector of 24-byte pages.
gaddr pages_of(int hero, int* count) {
    gaddr vec = r32(r32(gdm() + 0x120) + static_cast<gaddr>(hero - 1) * 4);
    gaddr begin = r32(vec);
    *count = static_cast<int>((r32(vec + 4) - begin) / 24);
    return begin;
}

// The next node of a std::map, as libstdc++'s _Rb_tree_increment (node: +4 parent, +8 left, +12 right).
gaddr map_next(gaddr x) {
    if (r32(x + 12)) {
        x = r32(x + 12);
        while (r32(x + 8)) x = r32(x + 8);
        return x;
    }
    gaddr y = r32(x + 4);
    while (x == r32(y + 12)) {
        x = y;
        y = r32(y + 4);
    }
    return r32(x + 12) != y ? y : x;
}

// UserDataManager +0x10: the talent bonuses of every hero (28 bytes each), which UserDataManager::init
// sums from the masks for team heroes only. Recomputed here for the base hero the same way.
void recompute_talent_bonuses(int hero) {
    gaddr u = udm();
    gaddr record = r32(u + 0x10) + static_cast<gaddr>(hero - 1) * 28;
    std::memset(g2h(record), 0, 28);
    bool all_types = call("_ZN15UserDataManager7getFlagE12UserDataType", {u, 69}) != 0;
    int count = 0;
    gaddr pages = pages_of(hero, &count);
    for (int j = 0; j < count; j++) {
        auto mask = static_cast<std::uint32_t>(get_int(mask_key(hero, j), 0));
        gaddr page = pages + static_cast<gaddr>(j) * 24, header = page + 4;
        for (gaddr node = r32(page + 0xc); node != header; node = map_next(node)) {
            gaddr talent = r32(node + 0x18);
            std::uint32_t bit = g_base[talent] < 32 ? g_base[talent] : 31;
            std::uint32_t type = r32(talent + 0xc);
            if (!((mask >> bit) & 1) || (!all_types && type - 6 <= 2)) continue;
            call_guest(sym("_ZN15UserDataManager16unlockHeroTalentEiiiib"),
                       {u, static_cast<std::uint32_t>(hero), static_cast<std::uint32_t>(j), r32(node + 0x10),
                        r32(node + 0x14), 0});
        }
    }
}

// Rolls the save data of hero `promoted` back to its base hero `base` (docs/research/hero-promotion.md,
// "План реализации отката"). `bagged` gets the weapon that went to the bag; false if there was none.
bool rollback_data(int promoted, int base, gaddr bagged) {
    gaddr u = udm(), g = gdm();
    auto P = static_cast<std::uint32_t>(promoted), B = static_cast<std::uint32_t>(base);
    Scratch s(64);
    gaddr team = s.p, gear = s.p + 8, first = s.p + 32;

    // Gear first: once the base hero is in the team, getHeroGearInfo calls the promoted one locked and
    // answers with its starting gear.
    for (std::uint32_t part = 1; part < 8; part++) {
        call("_ZN15UserDataManager15getHeroGearInfoEi12GearPartType", {gear, u, P, part});
        if (s32(r32(gear)) >= 0) call("_ZN15UserDataManager15setHeroGearInfoEi12GearPartTypeRK8GearInfo", {u, B, part, gear});
        else set_int(gear_key(base, static_cast<int>(part)), -1);
        set_int(gear_key(promoted, static_cast<int>(part)), -1);
    }
    call("_ZN15UserDataManager15getHeroGearInfoEi12GearPartType", {gear, u, P, 0});
    bool had_weapon = s32(r32(gear)) >= 0;
    if (had_weapon) {
        std::memcpy(g2h(bagged), g2h(gear), 24);
        call("_ZN15UserDataManager16addGearInfoToBagERK8GearInfo", {u, gear});
        // The base hero's starting weapon exactly as the game first gives it: its own type, quality and
        // effect, no upgrades (the owner's choice; the promotion instead passes a better quality on).
        call("_ZN15GameDataManager18getHeroFirstWeaponEi", {first, g, B});
        call("_ZN15UserDataManager15setHeroGearInfoEi12GearPartTypeRK8GearInfo", {u, B, 0, first});
    } else {
        set_int(gear_key(base, 0), -1);  // its pre-promotion weapon went to the bag back then
    }
    set_int(gear_key(promoted, 0), -1);

    for (std::uint32_t slot = 0; slot < 10; slot++) {
        call("_ZN15UserDataManager15getHeroTeamInfoEi", {team, u, slot});
        if (r32(team) != P) continue;
        w32(team, B);
        call("_ZN15UserDataManager15setHeroTeamInfoEiRK12HeroTeamInfo", {u, slot, team});
        break;
    }

    int count = 0;
    pages_of(promoted, &count);
    for (int j = 0; j < count; j++) set_int(mask_key(promoted, j), 0);

    // Experience: the promoted hero's, less the promotion's 900 if the game really gave them. It does
    // only when they make a new level (increaseHeroExp writes the experience only then); the base
    // hero's records still hold the values from before the promotion.
    int exp0 = hero_info(kHeroExp, base), level0 = hero_info(kHeroLevel, base);
    bool bonus = exp0 + kPromotionExp >= level_cap(level0);
    int exp = hero_info(kHeroExp, promoted), level = hero_info(kHeroLevel, promoted);
    if (bonus) {
        exp -= kPromotionExp;
        while (exp < 0 && level > kMinLevel) exp += level_cap(--level);
        if (exp < 0) exp = 0;
    }
    set_hero_info(kHeroExp, base, exp);
    set_hero_info(kHeroLevel, base, level);
    log(Level::Info, "rollback %d -> %d: level %d exp %d (was %d/%d, bonus %s)", promoted, base, level, exp,
        hero_info(kHeroLevel, promoted), hero_info(kHeroExp, promoted), bonus ? "given" : "lost");

    std::memset(g2h(r32(u + 0x10) + (P - 1) * 28), 0, 28);
    recompute_talent_bonuses(base);

    bool auto_p = call("_ZN15UserDataManager10isHeroAutoEi", {u, P}) != 0;
    bool auto_b = call("_ZN15UserDataManager10isHeroAutoEi", {u, B}) != 0;
    if (auto_p != auto_b) call("_ZN15UserDataManager13resetHeroAutoEi", {u, B});  // it toggles
    if (auto_p) call("_ZN15UserDataManager13resetHeroAutoEi", {u, P});
    if (call("_ZN15UserDataManager16isUnlockHeroAutoEi", {u, P})) call("_ZN15UserDataManager14unlockHeroAutoEi", {u, B});

    call("_ZN14ConquerManager18handleHeroTransferEii", {call("_ZN14ConquerManager11getInstanceEv", {}), P, B});
    return had_weapon;
}

// ---- the rollback on screen --------------------------------------------------------------------------
struct State {
    bool armed = false;  // the talent page asked UITransLayer for a rollback
    int slot = -1, promoted = 0, base = 0;
    gaddr layer = 0;     // the UITransLayer showing it
    bool building_confirm = false, building_weapon = false;
    bool holds_json = false;  // the screen loaded the base hero's skeleton
};
State g_rb;
gaddr g_bagged = 0;  // GearInfo of the weapon the last rollback put in the bag

std::unordered_map<gaddr, gaddr> g_scroll_labels;  // UITalentLayer -> the scroll's label
bool g_scroll_rollback = false;                    // what the current showTransButton decided

bool rollback_screen(gaddr layer) { return layer && layer == g_rb.layer; }
bool creating_screen() { return g_rb.armed && !g_rb.layer; }

void set_visible(gaddr node, bool v) { if (node) vcall(node, 0x90, {v ? 1u : 0u}); }
void set_enabled(gaddr item, bool v) { if (item) vcall(item, 0x1ec, {v ? 1u : 0u}); }

// The confirm window's std::function<void()>: its functor is the UITransLayer (8 bytes kept in place), its
// manager and invoker are host functions reached through import stubs.
void fn_manager(Call& c) {
    gaddr dest = c.r[0], src = c.r[1];
    switch (c.r[2]) {
    case 0: w32(dest, 0); break;    // __get_type_info: none
    case 1: w32(dest, src); break;  // __get_functor_ptr: stored in place
    case 2: w32(dest, r32(src)); w32(dest + 4, r32(src + 4)); break;  // __clone_functor
    default: break;                 // __destroy_functor: nothing to free
    }
    c.ret(0);
}

void demote(gaddr layer) {
    if (!rollback_screen(layer)) return;  // the screen is gone
    gaddr u = udm();
    if (call("_ZN15UserDataManager9isBagFullEv", {u})) {
        call("_ZN7UIPopup12popupBagFullEPN7cocos2d7CCLayerE", {layer});
        return;
    }
    if (!call("_Z15DecreaseCrystali15DataSourcesType", {kPrice, kStatsHeroTransfer})) {
        call("_ZN11UIBaseLayer11popBankHintEbi", {layer, 0, kPrice});
        return;
    }
    if (!g_bagged) g_bagged = gcalloc(1, 24);
    bool bagged = rollback_data(g_rb.promoted, g_rb.base, g_bagged);
    // A team hero's skeleton stays loaded: the screen's reference to the base hero's becomes the team's,
    // and the promoted hero's is let go, as the promotion does the other way round.
    g_rb.holds_json = false;
    call("_ZN15ResourceManager15releaseHeroJsonEi", {resources(), static_cast<std::uint32_t>(vocation(g_rb.promoted))});

    gaddr crystals = r32(layer + 0x124);  // as UITransLayer::onConfirm
    call("_Z18UpdateCrystalLabelPN7cocos2d15CCLabelProtocolE", {crystals ? crystals + 0xf8 : 0});
    w32(layer + 0x198, 4);  // state: done
    set_enabled(r32(layer + 0x158), false);
    set_enabled(r32(layer + 0x114), false);
    if (bagged) {
        g_rb.building_weapon = true;
        call("_ZN12UITransLayer9popWeaponEv", {layer});
        g_rb.building_weapon = false;
    } else {
        call("_ZN12UITransLayer12popWeaponYesEv", {layer});
    }
}

void fn_invoke(Call& c) { demote(r32(c.r[0])); }

const Registrar g_stubs({{"phx.rollback.fn_manager", fn_manager}, {"phx.rollback.fn_invoke", fn_invoke}});

gaddr confirm_window(gaddr layer) {
    Scratch fn(16);  // std::function<void()>: functor (8 bytes), manager, invoker
    w32(fn.p, layer);
    w32(fn.p + 8, import_function("phx.rollback.fn_manager"));
    w32(fn.p + 12, import_function("phx.rollback.fn_invoke"));
    g_rb.building_confirm = true;
    gaddr popup = call("_ZN7UIPopup21createUnlockSpellSlotEiSt8functionIFvvEE", {kPrice, fn.p});
    g_rb.building_confirm = false;
    return popup;  // the window copied the function; ours needs no destroying
}

// ---- hook handlers -----------------------------------------------------------------------------------
std::uint32_t original(Call& c, const Hook& h, int nargs) {
    switch (nargs) {
    case 0: return call(h.callee_addr, {});
    case 1: return call(h.callee_addr, {c.r[0]});
    case 2: return call(h.callee_addr, {c.r[0], c.r[1]});
    default: return call(h.callee_addr, {c.r[0], c.r[1], c.r[2]});
    }
}

// UITalentLayer::init: the scroll's label is not kept by the game; remember it per talent page.
void scroll_label(Call& c, const Hook& h) {
    gaddr label = original(c, h, 1);
    g_scroll_labels[c.r[4]] = label;
    c.ret(label);
}

// showTransButton asks whether the hero can be promoted; a promoted hero gets the scroll too, as "Undo".
void scroll_variant(Call& c, const Hook& h) {
    gaddr talent = c.r[4];
    int hero = s32(c.r[1]);
    int res = s32(original(c, h, 3));
    g_scroll_rollback = res == -1 && precursor(hero) > 0;
    if (g_scroll_rollback) res = hero;
    auto it = g_scroll_labels.find(talent);
    if (it != g_scroll_labels.end()) {
        gaddr label_text = g_scroll_rollback ? text(kScrollText)
                                             : call("_ZN15ResourceManager8getValueEPKc", {resources(), cstr("button_transfer")});
        vcall(it->second, 0x1ac, {label_text});  // setString
    }
    c.ret(static_cast<std::uint32_t>(res));
}

// The scroll pulses when the page is learned, as a call to promote; a rollback is no call to action.
void scroll_pulse(Call& c, const Hook& h) {
    if (!g_scroll_rollback) original(c, h, 1);
}

// onTransfer opens UITransLayer::create(slot, page not learned); for a promoted hero: the rollback screen.
void open_screen(Call& c, const Hook& h) {
    gaddr talent = c.r[4];
    std::uint32_t slot = c.r[0];
    gaddr anim = r32(talent + 0x118 + slot * 4);
    int hero = anim ? s32(vcall(anim, 0x118, {})) : 0;  // getTag
    int base = hero > 0 ? precursor(hero) : -1;
    g_rb = State{};
    if (base > 0) {
        g_rb.armed = true;
        g_rb.slot = static_cast<int>(slot);
        g_rb.promoted = hero;
        g_rb.base = base;
        log(Level::Info, "rollback screen for hero %d (base %d), party slot %u", hero, base, slot);
        c.ret(call(h.callee_addr, {slot, 0}));
        return;
    }
    c.ret(original(c, h, 2));
}

void screen_title(Call& c, const Hook& h) { c.ret(creating_screen() ? text(kScreenTitle) : original(c, h, 2)); }

void screen_title_font(Call& c, const Hook& h) {
    if (creating_screen() && lang() == 1) c.ret(call("_Z20CreateLabelForButtonRKSs", {c.r[0]}));
    else c.ret(original(c, h, 1));
}

// showTransHeros reads the party's heroes: the base hero goes in the middle instead of the promoted one.
void screen_heroes(Call& c, const Hook& h) {
    gaddr layer = c.r[5], vec = c.r[1];
    int slot = s32(c.r[6]);
    original(c, h, 2);
    if (!g_rb.armed || slot != g_rb.slot || (g_rb.layer && g_rb.layer != layer)) return;
    g_rb.layer = layer;
    if (!g_rb.holds_json) {  // its animation needs the skeleton; a hero out of the team has none loaded
        call("_ZN15ResourceManager14retainHeroJsonEi", {resources(), static_cast<std::uint32_t>(vocation(g_rb.base))});
        g_rb.holds_json = true;
    }
    gaddr begin = r32(vec);
    if ((r32(vec + 4) - begin) / 4 > static_cast<std::uint32_t>(slot)) w32(begin + static_cast<gaddr>(slot) * 4, static_cast<std::uint32_t>(g_rb.base));
}

// After hideOutShowIn: no promotion choices, the base hero's name and description, and "Info".
void screen_shown(Call& c, const Hook& h) {
    gaddr layer = c.r[4];
    original(c, h, 2);
    if (!rollback_screen(layer)) return;
    set_visible(r32(layer + 0x138), false);
    set_visible(r32(layer + 0x140), false);
    call("_ZN12UITransLayer14setInfoVisibleEb", {layer, 1});
}

void screen_touch(Call& c, const Hook& h) { c.ret(rollback_screen(c.r[4]) ? 0 : original(c, h, 2)); }

void screen_info(Call& c, const Hook& h) {
    gaddr layer = c.r[4];
    c.ret(rollback_screen(layer) ? confirm_window(layer) : original(c, h, 1));
}

void confirm_title(Call& c, const Hook& h) { c.ret(g_rb.building_confirm ? text(kPopupTitle) : original(c, h, 2)); }
void confirm_question(Call& c, const Hook& h) { c.ret(g_rb.building_confirm ? text(kQuestion) : original(c, h, 2)); }
void confirm_button(Call& c, const Hook& h) { c.ret(g_rb.building_confirm ? text(kConfirmButton) : original(c, h, 2)); }

void weapon_title(Call& c, const Hook& h) { c.ret(g_rb.building_weapon ? text(kPopupTitle) : original(c, h, 2)); }
void weapon_text(Call& c, const Hook& h) { c.ret(g_rb.building_weapon ? text(kWeaponText) : original(c, h, 2)); }
// The base hero has no promotion skill (getHeroTransferFirstSkillIndex would read past its pages).
void weapon_skill(Call& c, const Hook& h) { c.ret(g_rb.building_weapon ? 0 : original(c, h, 2)); }
// In place of the new skill's icon: the weapon that went to the bag, beside the starting one.
void weapon_icon(Call& c, const Hook& h) {
    c.ret(g_rb.building_weapon ? call("_Z14CreateGearIconRK8GearInfob", {g_bagged, 0}) : original(c, h, 3));
}

// The weapon window's OK reopens the talent page; after a rollback without the "new page" animation.
void weapon_done(Call& c, const Hook& h) {
    c.ret(g_rb.layer ? call(h.callee_addr, {c.r[0], 0}) : original(c, h, 2));
}

void screen_gone(Call& c, const Hook& h) {
    original(c, h, 1);
    if (!rollback_screen(c.r[6])) return;
    if (g_rb.holds_json) {
        call("_ZN15ResourceManager15releaseHeroJsonEi", {resources(), static_cast<std::uint32_t>(vocation(g_rb.base))});
    }
    g_rb = State{};
}

#define TALENT "_ZN13UITalentLayer"
#define TRANS "_ZN12UITransLayer"
#define GET_VALUE "_ZN15ResourceManager8getValueEPKc"
const HookRegistrar g_hooks({
    {TALENT "4initEv", 0x5bc, "_Z26CreateLabelForCircleButtonRKSs", scroll_label, "rollback: scroll label"},
    {TALENT "15showTransButtonEii", 0x5e, "_ZN15GameDataManager20getTransferHeroIndexEii", scroll_variant,
     "rollback: scroll for promoted heroes"},
    {TALENT "15showTransButtonEii", 0xec, "_Z20PlayAnimScaleForeverPN7cocos2d6CCNodeE", scroll_pulse,
     "rollback: scroll does not pulse"},
    {TALENT "10onTransferEPN7cocos2d8CCObjectE", 0x2a, TRANS "6createEib", open_screen, "rollback: open screen"},
    {TALENT "10onTransferEPN7cocos2d8CCObjectE", 0x66, TRANS "6createEib", open_screen, "rollback: open screen"},
    {TRANS "4initEv", 0x554, GET_VALUE, screen_title, "rollback: screen title"},
    {TRANS "4initEv", 0x564, "_Z19CreateLabelForTitleRKSs", screen_title_font, "rollback: zh screen title"},
    {TRANS "14showTransHerosEi", 0x32, "_ZN15UserDataManager16getSelectedHerosERSt6vectorIiSaIiEE", screen_heroes,
     "rollback: base hero in the middle"},
    {TRANS "13hideOutShowInEv", 0x34, TRANS "12showHeroInfoEb", screen_shown, "rollback: screen contents"},
    {TRANS "12ccTouchEndedEPN7cocos2d7CCTouchEPNS0_7CCEventE", 0x5c,
     "_Z20HeroBigContainsPointPN7cocos2d19DHSkeletonAnimationERKNS_7CCPointE", screen_touch, "rollback: no choice"},
    {TRANS "12ccTouchEndedEPN7cocos2d7CCTouchEPNS0_7CCEventE", 0x70,
     "_Z20HeroBigContainsPointPN7cocos2d19DHSkeletonAnimationERKNS_7CCPointE", screen_touch, "rollback: no choice"},
    {TRANS "6onInfoEPN7cocos2d8CCObjectE", 0x30, "_ZN14UIConvertLayer6createEi", screen_info,
     "rollback: confirm window"},
    {"_ZN7UIPopup21createUnlockSpellSlotEiSt8functionIFvvEE", 0x22, GET_VALUE, confirm_title,
     "rollback: confirm title"},
    {"_ZN7UIPopup21createUnlockSpellSlotEiSt8functionIFvvEE", 0x40, GET_VALUE, confirm_question,
     "rollback: confirm question"},
    {"_ZN7UIPopup16addConfirmButtonESt8functionIFvvEERKSs", 0x1cc, GET_VALUE, confirm_button,
     "rollback: confirm button"},
    {"_ZN7UIPopup20createTransferWeaponEiSt8functionIFvvEE", 0x28, GET_VALUE, weapon_title, "rollback: weapon title"},
    {"_ZN7UIPopup20createTransferWeaponEiSt8functionIFvvEE", 0x40, GET_VALUE, weapon_text, "rollback: weapon text"},
    {"_ZN7UIPopup20createTransferWeaponEiSt8functionIFvvEE", 0x11c, "_ZN15GameDataManager30getHeroTransferFirstSkillIndexEi",
     weapon_skill, "rollback: no new skill"},
    {"_ZN7UIPopup20createTransferWeaponEiSt8functionIFvvEE", 0x12e, "_Z15CreateSpellIconiib", weapon_icon,
     "rollback: bagged weapon icon"},
    {TRANS "12popWeaponYesEv", 0xa, TALENT "6createEib", weapon_done, "rollback: back to talents"},
    {TRANS "D2Ev", 0xe0, "_ZN15UserDataManager21handleHeroTransferEndEv", screen_gone, "rollback: screen closed"},
});

}  // namespace

}  // namespace phx
