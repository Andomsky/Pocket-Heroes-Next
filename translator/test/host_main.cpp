// Linux test host: loads the original libgame.so through the translator.
//
//   phx_host libgame.so --missing             imports without a host implementation
//   phx_host libgame.so                       load and run the constructors
//   phx_host libgame.so --jvm CLASSES APK     also start a JVM with the stand-in Java classes in CLASSES,
//                                             call JNI_OnLoad, register the natives and run phx.Harness
#include <jni.h>

#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "cpu.h"
#include "hle/hle.h"
#include "jni_bridge.h"
#include "loader.h"
#include "log.h"
#include "memory.h"

namespace {

JNIEnv* start_jvm(const std::string& classes, JavaVM** vm) {
    std::string cp = "-Djava.class.path=" + classes;
    JavaVMOption options[] = {{const_cast<char*>(cp.c_str()), nullptr}, {const_cast<char*>("-Xcheck:jni"), nullptr}};
    JavaVMInitArgs args{JNI_VERSION_1_8, 2, options, JNI_FALSE};
    JNIEnv* env = nullptr;
    if (JNI_CreateJavaVM(vm, reinterpret_cast<void**>(&env), &args) != JNI_OK) phx::fatal("cannot start the JVM");
    return env;
}

void check(JNIEnv* env, const char* what) {
    if (env->ExceptionCheck()) {
        env->ExceptionDescribe();
        phx::fatal("Java exception during %s", what);
    }
}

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
    if (mode == "--jvm") {
        if (argc < 5) phx::fatal("--jvm needs CLASSES and APK");
        env = start_jvm(argv[3], &vm);
    }

    phx::memory_init();
    phx::cpu_init();
    if (vm) phx::jni_init(vm);
    phx::GuestLibrary lib = phx::load_library(file, phx::kImageBase);
    phx::set_unwind_table(lib.base, lib.end, lib.exidx, lib.exidx_count);
    std::set<std::string> missing(lib.missing.begin(), lib.missing.end());
    std::printf("loaded at %08x-%08x, %zu constructors, %zu imports without a host implementation\n",
                lib.base, lib.end, lib.init_array.size(), missing.size());
    if (mode == "--missing") {
        for (auto& m : missing) std::printf("  %s\n", m.c_str());
        return 0;
    }
    phx::run_constructors(lib);
    std::printf("constructors done; JNI_OnLoad at %08x\n", lib.symbol("JNI_OnLoad"));
    if (!vm) return 0;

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
    jmethodID run = env->GetStaticMethodID(harness, "run", "(Ljava/lang/String;)V");
    check(env, "GetStaticMethodID(run)");
    jstring apk = env->NewStringUTF(argv[4]);
    env->CallStaticVoidMethod(harness, run, apk);
    check(env, "phx.Harness.run");
    vm->DestroyJavaVM();
    return 0;
}
