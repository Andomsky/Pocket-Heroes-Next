// libphx.so: what the game's Java code loads instead of the original 32-bit libgame.so.
//
// System.loadLibrary("phx") runs JNI_OnLoad below, which loads libgame_arm32.so (the untouched game
// engine, shipped next to libphx.so) into guest memory, runs its constructors and its own JNI_OnLoad, and
// registers host trampolines for its native methods. From then on the game's Java code calls the engine as
// it always did.
#include <dlfcn.h>
#include <sys/stat.h>
#include <jni.h>

#include <chrono>
#include <fstream>
#include <iterator>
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

constexpr const char* kGuestLibrary = "libgame_arm32.so";

phx::GuestLibrary g_lib;

std::string own_directory() {
    Dl_info info{};
    if (!dladdr(reinterpret_cast<void*>(&own_directory), &info) || !info.dli_fname) {
        phx::fatal("cannot find where libphx.so was loaded from");
    }
    std::string path = info.dli_fname;
    return path.substr(0, path.find_last_of('/') + 1);
}

// The journal of the test build reads <app files>/translator-last.txt on the next start.
void set_up_last_words() {
    std::ifstream cmdline("/proc/self/cmdline");
    std::string package;
    std::getline(cmdline, package, '\0');
    if (package.empty() || package.find('/') != std::string::npos) return;  // not an app process
    std::string dir = "/data/data/" + package + "/files";
    ::mkdir(dir.c_str(), 0700);
    phx::set_last_words_file((dir + "/translator-last.txt").c_str());
}

}  // namespace

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    auto started = std::chrono::steady_clock::now();
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    set_up_last_words();

    std::string path = own_directory() + kGuestLibrary;
    std::ifstream in(path, std::ios::binary);
    std::vector<std::uint8_t> file((std::istreambuf_iterator<char>(in)), {});
    if (file.empty()) phx::fatal("cannot read %s", path.c_str());

    phx::memory_init();
    phx::cpu_init();
    phx::jni_init(vm);
    g_lib = phx::load_library(file, phx::kImageBase);
    phx::install_hooks(g_lib);
    phx::set_unwind_table(g_lib.base, g_lib.end, g_lib.exidx, g_lib.exidx_count);
    for (auto& name : g_lib.missing) phx::log(phx::Level::Warn, "no host implementation for %s", name.c_str());
    phx::run_constructors(g_lib);

    std::uint32_t version;
    {
        phx::NativeFrame frame(env);
        version = static_cast<std::uint32_t>(phx::call_guest(g_lib.symbol("JNI_OnLoad"), {phx::guest_vm(), 0}));
    }
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        phx::fatal("Java exception in the game's JNI_OnLoad");
    }
    int natives = phx::register_natives(env, g_lib);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    phx::log(phx::Level::Info, "game engine ready in %lld ms: JNI %08x, %d natives", static_cast<long long>(ms),
             version, natives);
    return JNI_VERSION_1_6;
}

// next.pocketheroes.Engine: calls from the patch's Java code (see engine_actions.h), on the GL thread.
extern "C" JNIEXPORT void JNICALL Java_next_pocketheroes_Engine_addGoblinCoins(JNIEnv* env, jclass, jint n) {
    phx::add_goblin_coins(g_lib, env, n);
}
