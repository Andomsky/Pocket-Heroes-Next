// Linux test host: loads the original libgame.so through the translator.
//
//   phx_host libgame.so --missing             imports without a host implementation
//   phx_host libgame.so                       load and run the constructors
//   phx_host libgame.so --jvm CLASSES APK     also start a JVM with the stand-in Java classes in CLASSES,
//                                             call JNI_OnLoad, register the natives and run phx.Harness;
//                                             with PHX_PROBE_PRICES=1 it then prints what the engine knows
//                                             about every Google Play item (id, names, price, hero),
//                                             with PHX_PROBE_KEYS=1 the save keys per UserDataType
#ifdef PHX_WITH_JVM
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#endif
#include <jni.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "cpu.h"
#include "engine_actions.h"
#include "hooks.h"
#include "hle/hle.h"
#include "jni_bridge.h"
#include "loader.h"
#include "log.h"
#include "memory.h"

namespace {

// Honor 200 Pro in landscape is 2700x1224; half of that keeps llvmpipe quick.
constexpr int kWidth = 1350, kHeight = 612;

#ifdef PHX_WITH_JVM
// PHX_JVM_OPTS adds JVM options, separated by spaces (e.g. -Dphx.frames=600).
JNIEnv* start_jvm(const std::string& classes, JavaVM** vm) {
    static std::vector<std::string> strings = {"-Djava.class.path=" + classes, "-Xcheck:jni"};
    if (const char* extra = std::getenv("PHX_JVM_OPTS")) {
        std::istringstream in(extra);
        for (std::string opt; in >> opt;) strings.push_back(opt);
    }
    std::vector<JavaVMOption> options;
    for (auto& s : strings) options.push_back({s.data(), nullptr});
    JavaVMInitArgs args{JNI_VERSION_1_8, static_cast<jint>(options.size()), options.data(), JNI_FALSE};
    JNIEnv* env = nullptr;
    if (JNI_CreateJavaVM(vm, reinterpret_cast<void**>(&env), &args) != JNI_OK) phx::fatal("cannot start the JVM");
    return env;
}

// A std::string the game returned (old libstdc++: the object is one pointer to the characters).
std::string guest_string(phx::gaddr obj) { return phx::gstr(phx::r32(obj)); }

// Calls a PriceManager method that returns std::string: ARM passes the result's address in r0, `this` in r1.
std::string price_string(const phx::GuestLibrary& lib, const char* fn, phx::gaddr pm, std::uint32_t arg) {
    phx::gaddr out = phx::galloc(4);
    phx::call_guest(lib.symbol(fn), {out, pm, arg});
    return guest_string(out);
}

void probe_prices(const phx::GuestLibrary& lib) {
    phx::gaddr gdm = static_cast<phx::gaddr>(phx::call_guest(lib.symbol("_ZN15GameDataManager11getInstanceEv"), {}));
    phx::gaddr udm = static_cast<phx::gaddr>(phx::call_guest(lib.symbol("_ZN15UserDataManager11getInstanceEv"), {}));
    phx::gaddr info = phx::galloc(8);  // HeroTeamInfo: hero index, state
    for (std::uint32_t t = 0; t < 10; t++) {
        phx::call_guest(lib.symbol("_ZN15UserDataManager15getHeroTeamInfoEi"), {info, udm, t});
        std::printf("probe team %u role %s hero %d state %d\n", t,
                    price_string(lib, "_ZN15GameDataManager21getHeroRoleKeyByIndexEi", gdm, t).c_str(),
                    static_cast<std::int32_t>(phx::r32(info)), static_cast<std::int32_t>(phx::r32(info + 4)));
    }
    // UserDataType 0x15 is the goblin coin counter (IncreaseGoblinCoin reads and writes it).
    std::printf("probe goblin coins %d\n", static_cast<std::int32_t>(phx::call_guest(
                    lib.symbol("_ZN15UserDataManager13getGlobalInfoE12UserDataType"), {udm, 0x15})));
    phx::gaddr pm = static_cast<phx::gaddr>(phx::call_guest(lib.symbol("_ZN12PriceManager11getInstanceEv"), {}));
    for (std::uint32_t i = 0; i < 43; i++) {
        std::string id = price_string(lib, "_ZN12PriceManager16getItemIdByIndexEi", pm, i);
        std::string item = price_string(lib, "_ZN12PriceManager14getPayItemNameE11DHPaymentID", pm, i);
        std::string dollar = price_string(lib, "_ZN12PriceManager16getPayDollarNameE11DHPaymentID", pm, i);
        std::string game = price_string(lib, "_ZN12PriceManager14getPayGameNameE11DHPaymentID", pm, i);
        phx::gaddr key = phx::gstrdup(dollar.c_str());
        std::string price = price_string(lib, "_ZN12PriceManager20getDollarPriceStringEPKc", pm, key);
        auto team = static_cast<std::int32_t>(
            phx::call_guest(lib.symbol("_ZN12PriceManager17getTeamIndexByPidE11DHPaymentID"), {pm, i}));
        std::printf("probe %2u %-45s item=%-20s dollar=%-22s game=%-22s price=%-7s team=%d\n", i, id.c_str(),
                    item.c_str(), dollar.c_str(), game.c_str(), price.c_str(), team);
    }
}

// PHX_PROBE_KEYS=1: the save keys of UserDataManager by UserDataType, to read what the engine stores.
void probe_keys(const phx::GuestLibrary& lib) {
    phx::gaddr udm = static_cast<phx::gaddr>(phx::call_guest(lib.symbol("_ZN15UserDataManager11getInstanceEv"), {}));
    phx::gaddr prefix = lib.symbol("_ZN15UserDataManager15HERO_PREFIX_KEYE");
    std::printf("probe HERO_PREFIX_KEY %s\n", prefix ? guest_string(prefix).c_str() : "?");
    for (std::uint32_t t = 0; t < 96; t++)
        std::printf("probe key %u %s\n", t, phx::gstr(static_cast<phx::gaddr>(phx::call_guest(
                    lib.symbol("_ZN15UserDataManager6getKeyE12UserDataType"), {udm, t}))));  // const char*
}

// An off-screen GLES 2 context on Mesa (llvmpipe without a GPU), current on this thread.
void start_gl(int w, int h) {
    auto get_platform_display =
        reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    EGLDisplay dpy = get_platform_display ? get_platform_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr)
                                          : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major, minor;
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor)) phx::fatal("EGL: no display");
    const EGLint config_attrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
                                   EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
                                   EGL_DEPTH_SIZE, 16, EGL_STENCIL_SIZE, 8, EGL_NONE};
    EGLConfig config;
    EGLint n = 0;
    if (!eglChooseConfig(dpy, config_attrs, &config, 1, &n) || n == 0) phx::fatal("EGL: no config");
    const EGLint surface_attrs[] = {EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE};
    EGLSurface surface = eglCreatePbufferSurface(dpy, config, surface_attrs);
    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint context_attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    EGLContext context = eglCreateContext(dpy, config, EGL_NO_CONTEXT, context_attrs);
    if (surface == EGL_NO_SURFACE || context == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, surface, surface, context)) {
        phx::fatal("EGL: cannot make a context current (error %x)", eglGetError());
    }
    std::printf("GL: %s, %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
}

// The library next.pocketheroes.Engine works on, as libphx's g_lib.
const phx::GuestLibrary* g_game = nullptr;

// next.pocketheroes.Engine.addGoblinCoins(n), as libphx.so implements it.
void JNICALL add_goblin_coins(JNIEnv* env, jclass, jint n) { phx::add_goblin_coins(*g_game, env, n); }

// phx.Harness.script("CMD:ARG:ARG"): test steps that drive the engine directly (-Dphx.script).
//   promote:HERO:BRANCH  promotes HERO as the game does after payment (UserDataManager::handleHeroTransfer)
//   crystals:N           gives N crystals
//   lang:N               switches the game's language (DHLanguageType: 0 en, 2 ru, 3 sk, 4 de, 5 zh)
//   talent:SLOT          opens the talent page of party slot SLOT
//   team                 opens the team screen
//   tutorial:TYPE:STATE  sets a tutorial's state (UserDataType TYPE; 7 is done; team screen: 15)
//   slot:SLOT:PLACE      sets where team slot SLOT's hero is: -2 locked, -1 in reserve, 0..3 in the party
//   mask:HERO:PAGE:BITS  sets the learned talents of a talent page (the bonus cache is left as it was)
//   dump:HERO            prints what the save holds for HERO, and its starting weapon
//   zero:HERO            zeroes HERO's talent bonus record
//   fillbag              puts starting weapons of hero 1 in the bag until it is full
//   reinit               runs UserDataManager::init again: it appends 30 new bonus records but sums the
//                        team's bonuses into the first 30, on top of what they hold (zero them first)
void JNICALL run_script(JNIEnv* env, jclass, jstring jcmd) {
    const char* raw = env->GetStringUTFChars(jcmd, nullptr);
    std::string cmd = raw;
    env->ReleaseStringUTFChars(jcmd, raw);
    std::vector<std::string> a;
    std::stringstream in(cmd);
    for (std::string part; std::getline(in, part, ':');) a.push_back(part);
    auto num = [&](std::size_t i) { return static_cast<std::uint32_t>(i < a.size() ? std::stol(a[i]) : 0); };
    auto sym = [](const char* name) {
        phx::gaddr f = g_game->symbol(name);
        if (!f) phx::fatal("script: no %s", name);
        return f;
    };
    auto call = [&](const char* name, std::initializer_list<std::uint32_t> args) {
        return static_cast<std::uint32_t>(phx::call_guest(sym(name), args));
    };
    phx::NativeFrame frame(env);
    std::uint32_t udm = call("_ZN15UserDataManager11getInstanceEv", {});
    std::uint32_t gdm = call("_ZN15GameDataManager11getInstanceEv", {});
    // Save keys "<HERO_PREFIX_KEY><hero><type key><n>" as std::string the game never frees (refcount above 0).
    auto save_key = [&](std::uint32_t hero, const char* type_key, int n) {
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s%u%s%d", phx::gstr(phx::r32(sym("_ZN15UserDataManager15HERO_PREFIX_KEYE"))),
                      hero, type_key, n);
        auto len = static_cast<std::uint32_t>(std::strlen(buf));
        phx::gaddr rep = phx::galloc(12 + len + 1), obj = phx::galloc(4);
        phx::w32(rep, len); phx::w32(rep + 4, len); phx::w32(rep + 8, 3);
        std::memcpy(phx::g2h(rep + 12), buf, len + 1);
        phx::w32(obj, rep + 12);
        return obj;
    };
    const char* gear_type = phx::gstr(phx::r32(sym("_ZN15UserDataManager13HERO_GEAR_KEYE")));
    const char* mask_type = phx::gstr(call("_ZN15UserDataManager6getKeyE12UserDataType", {udm, 41}));
    auto saved = [&](phx::gaddr key) {
        return static_cast<int>(call("_ZN7dhPrefs13getEncryptIntERKSsi", {key, 0x7fffffff}));
    };
    auto page_count = [&](std::uint32_t hero) {  // GameDataManager +0x120: per hero a vector of 24-byte pages
        phx::gaddr vec = phx::r32(phx::r32(gdm + 0x120) + (hero - 1) * 4);
        return static_cast<int>((phx::r32(vec + 4) - phx::r32(vec)) / 24);
    };
    if (a[0] == "promote") {
        auto to = call("_ZN15GameDataManager20getTransferHeroIndexEii", {gdm, num(1), num(2)});
        std::printf("script: promote %u -> %d\n", num(1), static_cast<int>(to));
        // As UITransLayer and UIConvertLayer do: Begin loads the choices' skeletons, End lets go of the old one.
        call("_ZN15UserDataManager23handleHeroTransferBeginEi", {udm, num(1)});
        call("_ZN15UserDataManager18handleHeroTransferEii", {udm, num(1), to});
        call("_ZN15UserDataManager21handleHeroTransferEndEv", {udm});
    } else if (a[0] == "crystals") {
        call("_Z15IncreaseCrystali15DataSourcesTypeb", {num(1), 0x17, 0});
        std::printf("script: crystals now %d\n", static_cast<int>(call("_ZN15UserDataManager13getGlobalInfoE12UserDataType", {udm, 20})));
    } else if (a[0] == "lang") {
        call("_ZN15UserDataManager15setLanguageTypeE14DHLanguageType", {udm, num(1)});  // reloads fonts, strings
        std::printf("script: language %u\n", num(1));
    } else if (a[0] == "talent" || a[0] == "team") {
        // The talent page and the team screen draw from the UI atlases ui0 and ui1, which the title screen
        // and the tutorial battle leave unloaded (the game opens them only after the tutorial).
        std::uint32_t rm = call("_ZN15ResourceManager11getInstanceEv", {});
        call("_ZN15ResourceManager8reloadUIEv", {rm});
        for (const char* atlas : {"ui0", "ui1"}) {
            phx::gaddr chars = phx::gstrdup(atlas), rep = phx::galloc(16 + 4), obj = phx::galloc(4);
            phx::w32(rep, 3); phx::w32(rep + 4, 3); phx::w32(rep + 8, 0);  // a std::string the game may keep
            std::memcpy(phx::g2h(rep + 12), phx::gstr(chars), 4);
            phx::w32(obj, rep + 12);
            call("_ZN15ResourceManager9loadPlistERKSs", {rm, obj});
        }
        if (a[0] == "team") {
            // The team screen draws the heroes in reserve and the locked ones too. The game loads their
            // skeletons in ResourceManager::preloadUI behind a loading screen (with +0x19 set, retainHeroJson
            // only lists the files); here they load at once. retainHeroJson takes the vocation, not the hero.
            *static_cast<std::uint8_t*>(phx::g2h(rm + 0x19)) = 0;
            phx::gaddr team = phx::gcalloc(1, 12);  // std::vector<HeroTeamInfo>
            call("_ZN15UserDataManager18getAllHeroTeamInfoERSt6vectorI12HeroTeamInfoSaIS1_EE", {udm, team});
            for (phx::gaddr it = phx::r32(team); it != phx::r32(team + 4); it += 8)
                if (static_cast<int>(phx::r32(it + 4)) < 0)
                    call("_ZN15ResourceManager14retainHeroJsonEi",
                         {rm, call("_ZN15GameDataManager27getHeroVocationIndexByIndexEi", {gdm, phx::r32(it)})});
            // As UIStoryLayer::onTeam: new UITeamLayer (0x2c0 bytes), init through the vtable, autorelease.
            phx::gaddr layer = call("_Znwj", {0x2c0});
            call("_ZN11UITeamLayerC2Ev", {layer});
            if (!phx::call_guest(phx::r32(phx::r32(layer) + 0x18), {layer})) phx::fatal("script: UITeamLayer::init failed");
            call("_ZN7cocos2d8CCObject11autoreleaseEv", {layer});
            call("_ZN11UIBaseLayer12replaceSceneEPN7cocos2d7CCLayerE", {layer});
            std::printf("script: team screen\n");
            return;
        }
        // The talent tutorial (UserDataType 13) as UITalentLayer::endTutorial2 leaves it: done.
        call("_ZN15UserDataManager16setTutorialStateE12UserDataTypei", {udm, 13, 7});
        auto layer = call("_ZN13UITalentLayer6createEib", {num(1), 0});
        call("_ZN11UIBaseLayer12replaceSceneEPN7cocos2d7CCLayerE", {layer});
        std::printf("script: talent page of party slot %u\n", num(1));
    } else if (a[0] == "slot") {
        // HeroTeamInfo {hero, place}: place -2 locked, -1 unlocked and in reserve, 0..3 in the party.
        phx::gaddr info = phx::gcalloc(1, 8);
        call("_ZN15UserDataManager15getHeroTeamInfoEi", {info, udm, num(1)});
        phx::w32(info + 4, num(2));
        call("_ZN15UserDataManager15setHeroTeamInfoEiRK12HeroTeamInfo", {udm, num(1), info});
        std::printf("script: team slot %u hero %u place %d\n", num(1), phx::r32(info), static_cast<int>(num(2)));
    } else if (a[0] == "tutorial") {
        call("_ZN15UserDataManager16setTutorialStateE12UserDataTypei", {udm, num(1), num(2)});
        std::printf("script: tutorial %u state %u\n", num(1), num(2));
    } else if (a[0] == "mask") {
        call("_ZN7dhPrefs13setEncryptIntERKSsi", {save_key(num(1), mask_type, static_cast<int>(num(2))), num(3)});
        std::printf("script: hero %u page %u talents %u\n", num(1), num(2), num(3));
    } else if (a[0] == "fillbag") {
        phx::gaddr gear = phx::gcalloc(1, 24);
        call("_ZN15GameDataManager18getHeroFirstWeaponEi", {gear, gdm, 1});
        int added = 0;
        for (; added < 200 && !call("_ZN15UserDataManager9isBagFullEv", {udm}); added++)
            call("_ZN15UserDataManager16addGearInfoToBagERK8GearInfo", {udm, gear});
        std::printf("script: %d weapons put in the bag, full %u\n", added, call("_ZN15UserDataManager9isBagFullEv", {udm}));
    } else if (a[0] == "zero") {
        std::memset(phx::g2h(phx::r32(udm + 0x10) + (num(1) - 1) * 28), 0, 28);
        std::printf("script: hero %u talent bonuses zeroed\n", num(1));
    } else if (a[0] == "reinit") {
        call("_ZN15UserDataManager4initEv", {udm});
        std::printf("script: UserDataManager::init again\n");
    } else if (a[0] == "dump") {
        auto hero = num(1);
        auto info = [&](std::uint32_t t) {
            return static_cast<int>(call("_ZN15UserDataManager11getHeroInfoE12UserDataTypei", {udm, t, hero}));
        };
        std::printf("script: hero %u exp %d level %d page %d auto %u crystals %d\n", hero, info(37), info(38), info(40),
                    call("_ZN15UserDataManager10isHeroAutoEi", {udm, hero}),
                    static_cast<int>(call("_ZN15UserDataManager13getGlobalInfoE12UserDataType", {udm, 20})));
        phx::gaddr buf = phx::gcalloc(1, 32);
        std::printf("script: hero %u gear", hero);
        for (std::uint32_t part = 0; part < 8; part++) {
            call("_ZN15UserDataManager15getHeroGearInfoEi12GearPartType", {buf, udm, hero, part});
            std::printf(" %d/%d", static_cast<int>(phx::r32(buf)), static_cast<int>(phx::r32(buf + 0x10)));
        }
        std::printf("\nscript: team");
        for (std::uint32_t slot = 0; slot < 10; slot++) {
            call("_ZN15UserDataManager15getHeroTeamInfoEi", {buf, udm, slot});
            std::printf(" %d/%d", static_cast<int>(phx::r32(buf)), static_cast<int>(phx::r32(buf + 4)));
        }
        std::printf("\nscript: hero %u saved gear", hero);  // 0x7fffffff: no record
        for (int part = 0; part < 8; part++) std::printf(" %d", saved(save_key(hero, gear_type, part)));
        std::printf("\nscript: hero %u saved talents", hero);
        for (int page = 0, n = page_count(hero); page < n; page++)
            std::printf(" %d", saved(save_key(hero, mask_type, page)));
        phx::gaddr bag = phx::gcalloc(1, 12);  // std::vector<GearInfo>
        call("_ZN15UserDataManager18getGearInfoFromBagERSt6vectorI8GearInfoSaIS1_EE", {udm, bag});
        std::printf("\nscript: bag %u items (getBagCount %d)", (phx::r32(bag + 4) - phx::r32(bag)) / 24,
                    static_cast<int>(call("_ZN15UserDataManager11getBagCountEv", {udm})));
        call("_ZN15GameDataManager18getHeroFirstWeaponEi", {buf, gdm, hero});
        std::printf("\nscript: hero %u first weapon", hero);
        for (int i = 0; i < 6; i++) std::printf(" %d", static_cast<int>(phx::r32(buf + i * 4)));
        phx::gaddr rec = phx::r32(udm + 0x10) + (hero - 1) * 28;
        std::printf("\nscript: hero %u talent bonuses", hero);
        for (int i = 0; i < 7; i++) std::printf(" %d", static_cast<int>(phx::r32(rec + i * 4)));
        std::printf("\n");
        phx::gfree(buf);
    } else {
        phx::fatal("script: unknown command %s", cmd.c_str());
    }
    std::fflush(stdout);
}

// phx.Harness.saveFrame(path): the current frame as a binary PPM.
void JNICALL save_frame(JNIEnv* env, jclass, jstring jpath) {
    EGLint w = 0, h = 0;
    eglQuerySurface(eglGetCurrentDisplay(), eglGetCurrentSurface(EGL_DRAW), EGL_WIDTH, &w);
    eglQuerySurface(eglGetCurrentDisplay(), eglGetCurrentSurface(EGL_DRAW), EGL_HEIGHT, &h);
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(w) * h * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    const char* path = env->GetStringUTFChars(jpath, nullptr);
    if (FILE* f = std::fopen(path, "wb")) {
        std::fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (int y = h - 1; y >= 0; y--) {  // GL rows go bottom up
            for (int x = 0; x < w; x++) std::fwrite(&rgba[(static_cast<std::size_t>(y) * w + x) * 4], 1, 3, f);
        }
        std::fclose(f);
    }
    env->ReleaseStringUTFChars(jpath, path);
}

void check(JNIEnv* env, const char* what) {
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        phx::fatal("Java exception during %s", what);
    }
}

#endif

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s libgame.so [--missing | --jvm CLASSES APK]\n", argv[0]);
        return 2;
    }
    std::ifstream in(argv[1], std::ios::binary);
    std::vector<std::uint8_t> file((std::istreambuf_iterator<char>(in)), {});
    if (file.empty()) phx::fatal("cannot read %s", argv[1]);
    std::string mode = argc > 2 ? argv[2] : "";

    JavaVM* vm = nullptr;
    JNIEnv* env = nullptr;
#ifdef PHX_WITH_JVM
    if (mode == "--jvm") {
        if (argc < 5) phx::fatal("--jvm needs CLASSES and APK");
        env = start_jvm(argv[3], &vm);
    }
#endif

    phx::memory_init();
    phx::cpu_init();
    if (vm) phx::jni_init(vm);
    phx::GuestLibrary lib = phx::load_library(file, phx::kImageBase);
    int hooks = phx::install_hooks(lib);
    phx::set_unwind_table(lib.base, lib.end, lib.exidx, lib.exidx_count);
    std::set<std::string> missing(lib.missing.begin(), lib.missing.end());
    std::printf("loaded at %08x-%08x, %zu constructors, %zu imports without a host implementation\n",
                lib.base, lib.end, lib.init_array.size(), missing.size());
    std::printf("%d hooks applied\n", hooks);
    if (mode == "--missing") {
        for (auto& m : missing) std::printf("  %s\n", m.c_str());
        return 0;
    }
    phx::run_constructors(lib);
    std::printf("constructors done; JNI_OnLoad at %08x\n", lib.symbol("JNI_OnLoad"));

    // The game's own copies of the libc ctype functions read the data the translator exports.
    struct Probe { const char* fn; std::uint32_t arg, expect; };
    const Probe probes[] = {{"isspace", ' ', 1}, {"isspace", '<', 0}, {"isspace", '\n', 1},
                            {"tolower", 'A', 'a'}, {"tolower", '<', '<'}, {"toupper", 'z', 'Z'}};
    int bad = 0;
    for (const Probe& p : probes) {
        phx::gaddr fn = lib.symbol(p.fn);
        if (!fn) continue;
        auto got = static_cast<std::uint32_t>(phx::call_guest(fn, {p.arg}));
        bool ok = p.expect == 1 ? got != 0 : got == p.expect;
        if (!ok) bad++;
        std::printf("  %s(%#x) = %#x %s\n", p.fn, p.arg, got, ok ? "ok" : "WRONG");
    }
    if (bad) phx::fatal("%d ctype probes failed", bad);
    if (!vm) return 0;
#ifdef PHX_WITH_JVM

    std::uint32_t version;
    {
        phx::NativeFrame frame(env);
        version = static_cast<std::uint32_t>(phx::call_guest(lib.symbol("JNI_OnLoad"), {phx::guest_vm(), 0}));
    }
    std::printf("JNI_OnLoad returned %08x\n", version);
    check(env, "JNI_OnLoad");
    std::printf("registered %d natives\n", phx::register_natives(env, lib));

    jclass harness = env->FindClass("phx/Harness");
    check(env, "FindClass(phx/Harness)");
    JNINativeMethod host_natives[] = {{const_cast<char*>("saveFrame"), const_cast<char*>("(Ljava/lang/String;)V"),
                                       reinterpret_cast<void*>(&save_frame)},
                                      {const_cast<char*>("script"), const_cast<char*>("(Ljava/lang/String;)V"),
                                       reinterpret_cast<void*>(&run_script)}};
    env->RegisterNatives(harness, host_natives, 2);
    check(env, "RegisterNatives(phx/Harness)");
    g_game = &lib;
    jclass engine = env->FindClass("next/pocketheroes/Engine");
    check(env, "FindClass(next/pocketheroes/Engine)");
    JNINativeMethod engine_natives[] = {{const_cast<char*>("addGoblinCoins"), const_cast<char*>("(I)V"),
                                         reinterpret_cast<void*>(&add_goblin_coins)}};
    env->RegisterNatives(engine, engine_natives, 1);
    check(env, "RegisterNatives(next/pocketheroes/Engine)");
    start_gl(kWidth, kHeight);
    jmethodID run = env->GetStaticMethodID(harness, "run", "(Ljava/lang/String;II)V");
    check(env, "GetStaticMethodID(run)");
    jstring apk = env->NewStringUTF(argv[4]);
    env->CallStaticVoidMethod(harness, run, apk, kWidth, kHeight);
    check(env, "phx.Harness.run");
    if (std::getenv("PHX_PROBE_PRICES")) probe_prices(lib);
    if (std::getenv("PHX_PROBE_KEYS")) probe_keys(lib);
    // Not DestroyJavaVM: it waits for every attached thread, and the game's own threads never end.
    std::fflush(nullptr);
    std::_Exit(0);
#endif
    return 0;
}
