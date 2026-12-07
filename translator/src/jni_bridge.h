// JNI in both directions between the 32-bit guest and the host JVM.
//
// Guest -> Java: the guest sees a JNIEnv and a JavaVM whose function tables are import stubs. Java object
// references become 32-bit handles: (index << 2) | 1 for local, | 2 for global, | 3 for weak global.
// Method and field IDs become small numbers that remember their signatures, which is how variadic Call*
// arguments are read. Local handles die with the native call that made them, as JNI local refs do.
//
// Java -> guest: host trampolines registered with RegisterNatives convert arguments and run the guest's
// Java_* function (see natives.cpp).
#pragma once

#include <jni.h>

#include <cstdint>

#include "loader.h"
#include "memory.h"

namespace phx {

void jni_init(JavaVM* vm);   // builds the guest JNIEnv and JavaVM
gaddr guest_env();
gaddr guest_vm();

std::uint32_t local_handle(jobject o);  // new guest local handle for a host local reference
jobject host_ref(std::uint32_t handle);

// Brackets a Java -> guest call on the current thread: sets the host JNIEnv the guest's JNI calls use and
// drops the guest local handles the call created.
class NativeFrame {
public:
    explicit NativeFrame(JNIEnv* env);
    ~NativeFrame();
    NativeFrame(const NativeFrame&) = delete;
    NativeFrame& operator=(const NativeFrame&) = delete;

private:
    JNIEnv* saved_env_;
    std::size_t saved_locals_;
};

// Registers host trampolines for every native method libgame.so implements; returns how many were
// registered. Classes the patched APK no longer has are skipped.
int register_natives(JNIEnv* env, const GuestLibrary& lib);

}  // namespace phx
