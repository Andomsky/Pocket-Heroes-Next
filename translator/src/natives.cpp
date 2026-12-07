// Java -> guest: one host trampoline per native method of libgame.so (see jni_bridge.h).
//
// The game's Java code declares its natives as usual; libphx registers these trampolines for them with
// RegisterNatives. A trampoline lays its arguments out as the guest's soft-float AAPCS expects (guest
// JNIEnv, the class handle, then the parameters; 64-bit values on an even word) and runs the guest's
// Java_* function.
#include <array>
#include <cstring>
#include <map>
#include <string>
#include <type_traits>
#include <vector>

#include "cpu.h"
#include "jni_bridge.h"
#include "log.h"

namespace phx {

namespace {

constexpr int kMaxNatives = 64;
gaddr g_fn[kMaxNatives];

struct Words {
    std::array<std::uint32_t, 16> w{};
    std::size_t n = 0;

    void add(std::uint32_t v) { w[n++] = v; }
    void add64(std::uint64_t v) {
        if (n & 1) n++;
        add(static_cast<std::uint32_t>(v));
        add(static_cast<std::uint32_t>(v >> 32));
    }
};

template <class T>
void put(Words& w, T v) {
    if constexpr (std::is_pointer_v<T>) {  // jobject, jstring, jarray, ...
        w.add(local_handle(v));
    } else if constexpr (std::is_same_v<T, jlong>) {
        w.add64(static_cast<std::uint64_t>(v));
    } else if constexpr (std::is_same_v<T, jdouble>) {
        std::uint64_t b;
        std::memcpy(&b, &v, 8);
        w.add64(b);
    } else if constexpr (std::is_same_v<T, jfloat>) {
        std::uint32_t b;
        std::memcpy(&b, &v, 4);
        w.add(b);
    } else {
        w.add(static_cast<std::uint32_t>(static_cast<std::int32_t>(v)));
    }
}

template <class R>
R result(std::uint64_t r) {
    if constexpr (std::is_void_v<R>) {
        return;
    } else if constexpr (std::is_pointer_v<R>) {
        return static_cast<R>(host_ref(static_cast<std::uint32_t>(r)));
    } else if constexpr (std::is_same_v<R, jlong>) {
        return static_cast<jlong>(r);
    } else if constexpr (std::is_same_v<R, jfloat>) {
        float f;
        std::uint32_t b = static_cast<std::uint32_t>(r);
        std::memcpy(&f, &b, 4);
        return f;
    } else if constexpr (std::is_same_v<R, jdouble>) {
        double d;
        std::memcpy(&d, &r, 8);
        return d;
    } else {
        return static_cast<R>(static_cast<std::uint32_t>(r));
    }
}

template <int I, class R, class... A>
R JNICALL trampoline(JNIEnv* env, jclass cls, A... args) {
    NativeFrame frame(env);
    Words w;
    w.add(guest_env());
    w.add(local_handle(cls));
    (put(w, args), ...);
    std::uint64_t r = call_guest(g_fn[I], w.w.data(), w.n);
    return result<R>(r);
}

struct NativeDef {
    const char* cls;
    const char* name;
    const char* sig;
    void* fn;
};

constexpr int kBase = __COUNTER__;
#define N(CLS, NAME, SIG, R, ...)                                                                             \
    NativeDef {                                                                                               \
        CLS, NAME, SIG,                                                                                       \
            reinterpret_cast<void*>(&trampoline<__COUNTER__ - kBase - 1, R __VA_OPT__(, ) __VA_ARGS__>)       \
    }

#define PROMO "com/droidhang/crosspromotion/CrossPromotionUtil"
#define FB "com/hz/game/be/sns/DHFacebook"
#define BE "com/hz/game/be/util/BEUtil"
#define REN "org/cocos2dx/lib/Cocos2dxRenderer"

// The natives the game's Java classes declare and libgame.so exports (BEUtil.getChannel is exported but
// never declared, so it has no entry).
const NativeDef kNatives[] = {
    N(PROMO, "nOnExitGame", "()V", void),
    N(PROMO, "nShouldDisplayCrossPromotion", "()Z", jboolean),
    N("com/droidhang/pay/DHGooglePaymentUtil", "nPaidOk", "(Ljava/lang/String;Ljava/lang/String;)V", void, jstring, jstring),
    N("com/droidhang/uicontrol/DHEditBox", "onEditBoxClose", "(Ljava/lang/String;)V", void, jstring),
    N("com/droidhang/uicontrol/DHMessageBox", "onMessageBoxClose", "()V", void),
    N(FB, "nOnDeleteRequestFail", "(Ljava/lang/String;)V", void, jstring),
    N(FB, "nOnDeleteRequestSucceed", "(Ljava/lang/String;)V", void, jstring),
    N(FB, "nOnDeleteRequestsFail", "(Ljava/lang/String;)V", void, jstring),
    N(FB, "nOnDeleteRequestsSucceed", "(Ljava/lang/String;)V", void, jstring),
    N(FB, "nOnGetFriendsInfoFail", "()V", void),
    N(FB, "nOnGetFriendsInfoSucceed", "(Ljava/util/List;)V", void, jobject),
    N(FB, "nOnGetMyInfoFail", "()V", void),
    N(FB, "nOnGetMyInfoSucceed", "(Lcom/hz/game/be/sns/FBUser;)V", void, jobject),
    N(FB, "nOnOpenSessionFail", "()V", void),
    N(FB, "nOnOpenSessionSucceed", "()V", void),
    N(FB, "nOnReceiveRequestFail", "(Ljava/lang/String;)V", void, jstring),
    N(FB, "nOnReceiveRequestSucceed", "(Lcom/hz/game/be/sns/FBReq;)V", void, jobject),
    N(FB, "nOnReceiveRequestsFail", "()V", void),
    N(FB, "nOnReceiveRequestsSucceed", "(Ljava/util/List;)V", void, jobject),
    N(FB, "nOnSendRequestFail", "()V", void),
    N(FB, "nOnSendRequestSucceed", "()V", void),
    N(FB, "nOnShareFail", "()V", void),
    N(FB, "nOnShareSucceed", "()V", void),
    N(BE, "nAddCoins", "(I)V", void, jint),
    N(BE, "nSelectLanguage", "(I)V", void, jint),
    N(BE, "nCompletedVideo", "()V", void),
    N(BE, "nOnRated", "()V", void),
    N(BE, "nOnWindowFocusChanged", "(I)V", void, jint),
    N(BE, "nPostDHNotificationLevelRank", "(I)V", void, jint),
    N(BE, "nPostGoogleSignInMsg", "()V", void),
    N(BE, "nPostGoogleSignOutMsg", "()V", void),
    N(BE, "nVP", "(Ljava/lang/String;)I", jint, jstring),
    N("org/cocos2dx/lib/Cocos2dxAccelerometer", "onSensorChanged", "(FFFJ)V", void, jfloat, jfloat, jfloat, jlong),
    N("org/cocos2dx/lib/Cocos2dxBitmap", "nativeInitBitmapDC", "(II[B)V", void, jint, jint, jbyteArray),
    N("org/cocos2dx/lib/Cocos2dxETCLoader", "nativeSetTextureInfo", "(II[BI)V", void, jint, jint, jbyteArray, jint),
    N("org/cocos2dx/lib/Cocos2dxHelper", "nativeSetApkPath", "(Ljava/lang/String;)V", void, jstring),
    N("org/cocos2dx/lib/Cocos2dxHelper", "nativeSetEditTextDialogResult", "([B)V", void, jbyteArray),
    N(REN, "nativeDeleteBackward", "()V", void),
    N(REN, "nativeGetContentText", "()Ljava/lang/String;", jstring),
    N(REN, "nativeInit", "(IILandroid/content/Context;Landroid/opengl/GLSurfaceView;)V", void, jint, jint, jobject, jobject),
    N(REN, "nativeInsertText", "(Ljava/lang/String;)V", void, jstring),
    N(REN, "nativeKeyDown", "(I)Z", jboolean, jint),
    N(REN, "nativeOnPause", "()V", void),
    N(REN, "nativeOnResume", "()V", void),
    N(REN, "nativeRender", "()V", void),
    N(REN, "nativeTouchesBegin", "(IFF)V", void, jint, jfloat, jfloat),
    N(REN, "nativeTouchesCancel", "([I[F[F)V", void, jintArray, jfloatArray, jfloatArray),
    N(REN, "nativeTouchesEnd", "(IFF)V", void, jint, jfloat, jfloat),
    N(REN, "nativeTouchesMove", "([I[F[F)V", void, jintArray, jfloatArray, jfloatArray),
};
constexpr int kCount = sizeof(kNatives) / sizeof(kNatives[0]);
static_assert(kCount == __COUNTER__ - kBase - 1, "every native needs its own trampoline index");
static_assert(kCount <= kMaxNatives);

#undef N
#undef PROMO
#undef FB
#undef BE
#undef REN

// "Java_" + class + "_" + method, escaped as the JNI specification requires.
std::string jni_symbol(const char* cls, const char* name) {
    std::string out = "Java_";
    auto escape = [&](const char* s) {
        for (; *s; s++) {
            char ch = *s;
            if (ch == '/') out += '_';
            else if (ch == '_') out += "_1";
            else if (ch == ';') out += "_2";
            else if (ch == '[') out += "_3";
            else if (ch == '$') out += "_00024";
            else out += ch;
        }
    };
    escape(cls);
    out += '_';
    escape(name);
    return out;
}

}  // namespace

int register_natives(JNIEnv* env, const GuestLibrary& lib) {
    std::map<std::string, std::vector<JNINativeMethod>> by_class;
    for (int i = 0; i < kCount; i++) {
        const NativeDef& d = kNatives[i];
        g_fn[i] = lib.symbol(jni_symbol(d.cls, d.name).c_str());
        if (!g_fn[i]) {
            log(Level::Warn, "libgame.so has no %s", jni_symbol(d.cls, d.name).c_str());
            continue;
        }
        by_class[d.cls].push_back({const_cast<char*>(d.name), const_cast<char*>(d.sig), d.fn});
    }
    int registered = 0;
    for (auto& [cls_name, methods] : by_class) {
        jclass cls = env->FindClass(cls_name.c_str());
        if (!cls) {
            env->ExceptionClear();
            log(Level::Info, "class %s is gone; its natives are not registered", cls_name.c_str());
            continue;
        }
        if (env->RegisterNatives(cls, methods.data(), static_cast<jint>(methods.size())) != JNI_OK) {
            env->ExceptionDescribe();
            env->ExceptionClear();
            fatal("RegisterNatives failed for %s", cls_name.c_str());
        }
        registered += static_cast<int>(methods.size());
        env->DeleteLocalRef(cls);
    }
    return registered;
}

}  // namespace phx
