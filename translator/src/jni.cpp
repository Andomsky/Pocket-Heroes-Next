// The guest's JNIEnv and JavaVM (see jni_bridge.h).
#include <cstring>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "cpu.h"
#include "imports.h"
#include "jni_bridge.h"
#include "log.h"

namespace phx {

namespace {

// JNINativeInterface in the order of the JNI 1.6 specification ("reserved" slots are null).
const char* const kEnvNames[] = {
    "reserved", "reserved", "reserved", "reserved", "GetVersion", "DefineClass", "FindClass",
    "FromReflectedMethod", "FromReflectedField", "ToReflectedMethod", "GetSuperclass", "IsAssignableFrom",
    "ToReflectedField", "Throw", "ThrowNew", "ExceptionOccurred", "ExceptionDescribe", "ExceptionClear",
    "FatalError", "PushLocalFrame", "PopLocalFrame", "NewGlobalRef", "DeleteGlobalRef", "DeleteLocalRef",
    "IsSameObject", "NewLocalRef", "EnsureLocalCapacity", "AllocObject", "NewObject", "NewObjectV",
    "NewObjectA", "GetObjectClass", "IsInstanceOf", "GetMethodID", "CallObjectMethod", "CallObjectMethodV",
    "CallObjectMethodA", "CallBooleanMethod", "CallBooleanMethodV", "CallBooleanMethodA", "CallByteMethod",
    "CallByteMethodV", "CallByteMethodA", "CallCharMethod", "CallCharMethodV", "CallCharMethodA",
    "CallShortMethod", "CallShortMethodV", "CallShortMethodA", "CallIntMethod", "CallIntMethodV",
    "CallIntMethodA", "CallLongMethod", "CallLongMethodV", "CallLongMethodA", "CallFloatMethod",
    "CallFloatMethodV", "CallFloatMethodA", "CallDoubleMethod", "CallDoubleMethodV", "CallDoubleMethodA",
    "CallVoidMethod", "CallVoidMethodV", "CallVoidMethodA", "CallNonvirtualObjectMethod",
    "CallNonvirtualObjectMethodV", "CallNonvirtualObjectMethodA", "CallNonvirtualBooleanMethod",
    "CallNonvirtualBooleanMethodV", "CallNonvirtualBooleanMethodA", "CallNonvirtualByteMethod",
    "CallNonvirtualByteMethodV", "CallNonvirtualByteMethodA", "CallNonvirtualCharMethod",
    "CallNonvirtualCharMethodV", "CallNonvirtualCharMethodA", "CallNonvirtualShortMethod",
    "CallNonvirtualShortMethodV", "CallNonvirtualShortMethodA", "CallNonvirtualIntMethod",
    "CallNonvirtualIntMethodV", "CallNonvirtualIntMethodA", "CallNonvirtualLongMethod",
    "CallNonvirtualLongMethodV", "CallNonvirtualLongMethodA", "CallNonvirtualFloatMethod",
    "CallNonvirtualFloatMethodV", "CallNonvirtualFloatMethodA", "CallNonvirtualDoubleMethod",
    "CallNonvirtualDoubleMethodV", "CallNonvirtualDoubleMethodA", "CallNonvirtualVoidMethod",
    "CallNonvirtualVoidMethodV", "CallNonvirtualVoidMethodA", "GetFieldID", "GetObjectField",
    "GetBooleanField", "GetByteField", "GetCharField", "GetShortField", "GetIntField", "GetLongField",
    "GetFloatField", "GetDoubleField", "SetObjectField", "SetBooleanField", "SetByteField", "SetCharField",
    "SetShortField", "SetIntField", "SetLongField", "SetFloatField", "SetDoubleField", "GetStaticMethodID",
    "CallStaticObjectMethod", "CallStaticObjectMethodV", "CallStaticObjectMethodA", "CallStaticBooleanMethod",
    "CallStaticBooleanMethodV", "CallStaticBooleanMethodA", "CallStaticByteMethod", "CallStaticByteMethodV",
    "CallStaticByteMethodA", "CallStaticCharMethod", "CallStaticCharMethodV", "CallStaticCharMethodA",
    "CallStaticShortMethod", "CallStaticShortMethodV", "CallStaticShortMethodA", "CallStaticIntMethod",
    "CallStaticIntMethodV", "CallStaticIntMethodA", "CallStaticLongMethod", "CallStaticLongMethodV",
    "CallStaticLongMethodA", "CallStaticFloatMethod", "CallStaticFloatMethodV", "CallStaticFloatMethodA",
    "CallStaticDoubleMethod", "CallStaticDoubleMethodV", "CallStaticDoubleMethodA", "CallStaticVoidMethod",
    "CallStaticVoidMethodV", "CallStaticVoidMethodA", "GetStaticFieldID", "GetStaticObjectField",
    "GetStaticBooleanField", "GetStaticByteField", "GetStaticCharField", "GetStaticShortField",
    "GetStaticIntField", "GetStaticLongField", "GetStaticFloatField", "GetStaticDoubleField",
    "SetStaticObjectField", "SetStaticBooleanField", "SetStaticByteField", "SetStaticCharField",
    "SetStaticShortField", "SetStaticIntField", "SetStaticLongField", "SetStaticFloatField",
    "SetStaticDoubleField", "NewString", "GetStringLength", "GetStringChars", "ReleaseStringChars",
    "NewStringUTF", "GetStringUTFLength", "GetStringUTFChars", "ReleaseStringUTFChars", "GetArrayLength",
    "NewObjectArray", "GetObjectArrayElement", "SetObjectArrayElement", "NewBooleanArray", "NewByteArray",
    "NewCharArray", "NewShortArray", "NewIntArray", "NewLongArray", "NewFloatArray", "NewDoubleArray",
    "GetBooleanArrayElements", "GetByteArrayElements", "GetCharArrayElements", "GetShortArrayElements",
    "GetIntArrayElements", "GetLongArrayElements", "GetFloatArrayElements", "GetDoubleArrayElements",
    "ReleaseBooleanArrayElements", "ReleaseByteArrayElements", "ReleaseCharArrayElements",
    "ReleaseShortArrayElements", "ReleaseIntArrayElements", "ReleaseLongArrayElements",
    "ReleaseFloatArrayElements", "ReleaseDoubleArrayElements", "GetBooleanArrayRegion", "GetByteArrayRegion",
    "GetCharArrayRegion", "GetShortArrayRegion", "GetIntArrayRegion", "GetLongArrayRegion",
    "GetFloatArrayRegion", "GetDoubleArrayRegion", "SetBooleanArrayRegion", "SetByteArrayRegion",
    "SetCharArrayRegion", "SetShortArrayRegion", "SetIntArrayRegion", "SetLongArrayRegion",
    "SetFloatArrayRegion", "SetDoubleArrayRegion", "RegisterNatives", "UnregisterNatives", "MonitorEnter",
    "MonitorExit", "GetJavaVM", "GetStringRegion", "GetStringUTFRegion", "GetPrimitiveArrayCritical",
    "ReleasePrimitiveArrayCritical", "GetStringCritical", "ReleaseStringCritical", "NewWeakGlobalRef",
    "DeleteWeakGlobalRef", "ExceptionCheck", "NewDirectByteBuffer", "GetDirectBufferAddress",
    "GetDirectBufferCapacity", "GetObjectRefType",
};
static_assert(sizeof(kEnvNames) / sizeof(kEnvNames[0]) == 233, "JNI 1.6 table size");

const char* const kVmNames[] = {"reserved", "reserved", "reserved", "DestroyJavaVM", "AttachCurrentThread",
                                "DetachCurrentThread", "GetEnv", "AttachCurrentThreadAsDaemon"};

JavaVM* g_vm = nullptr;
gaddr g_genv = 0, g_gvm = 0;
thread_local JNIEnv* t_env = nullptr;

JNIEnv* env() {
    if (!t_env && g_vm->GetEnv(reinterpret_cast<void**>(&t_env), JNI_VERSION_1_6) != JNI_OK) {
        fatal("the game used JNI on a thread that is not attached to Java");
    }
    return t_env;
}

// ---- references ----
thread_local std::vector<jobject> t_locals(1, nullptr);
thread_local std::vector<std::size_t> t_frames;
std::mutex g_ref_mu;
std::vector<jobject> g_globals(1, nullptr), g_weaks(1, nullptr);
std::vector<std::uint32_t> g_free_globals, g_free_weaks;

std::uint32_t add_global(std::vector<jobject>& table, std::vector<std::uint32_t>& free, jobject o, std::uint32_t kind) {
    std::lock_guard<std::mutex> lock(g_ref_mu);
    std::uint32_t i;
    if (!free.empty()) { i = free.back(); free.pop_back(); table[i] = o; }
    else { i = static_cast<std::uint32_t>(table.size()); table.push_back(o); }
    return (i << 2) | kind;
}

jobject take_global(std::vector<jobject>& table, std::vector<std::uint32_t>& free, std::uint32_t h) {
    std::lock_guard<std::mutex> lock(g_ref_mu);
    std::uint32_t i = h >> 2;
    if (i == 0 || i >= table.size() || !table[i]) return nullptr;
    jobject o = table[i];
    table[i] = nullptr;
    free.push_back(i);
    return o;
}

// ---- method and field IDs ----
struct Member {
    void* id;
    std::vector<char> args;  // one letter per parameter; 'L' for objects and arrays
    char ret;                // return (method) or value (field) type
};
std::shared_mutex g_member_mu;
std::vector<std::unique_ptr<Member>> g_members(1);
std::unordered_map<void*, std::uint32_t> g_member_index;

char type_letter(const char*& p) {
    char t = *p;
    if (t == '[') {
        while (*p == '[') p++;
        if (*p == 'L') while (*p && *p != ';') p++;
        p++;
        return 'L';
    }
    if (t == 'L') {
        while (*p && *p != ';') p++;
        p++;
        return 'L';
    }
    p++;
    return t;
}

std::uint32_t member_id(void* id, const char* sig) {
    if (!id) return 0;
    {
        std::shared_lock<std::shared_mutex> lock(g_member_mu);
        auto it = g_member_index.find(id);
        if (it != g_member_index.end()) return it->second;
    }
    auto m = std::make_unique<Member>();
    m->id = id;
    const char* p = sig;
    if (*p == '(') {
        p++;
        while (*p && *p != ')') m->args.push_back(type_letter(p));
        if (*p == ')') p++;
    }
    m->ret = type_letter(p);
    std::unique_lock<std::shared_mutex> lock(g_member_mu);
    auto it = g_member_index.find(id);
    if (it != g_member_index.end()) return it->second;
    std::uint32_t gid = static_cast<std::uint32_t>(g_members.size());
    g_members.push_back(std::move(m));
    g_member_index.emplace(id, gid);
    return gid;
}

const Member& member(std::uint32_t gid) {
    std::shared_lock<std::shared_mutex> lock(g_member_mu);
    if (gid == 0 || gid >= g_members.size()) fatal("the game used an invalid JNI method or field ID %u", gid);
    return *g_members[gid];
}

// ---- type families ----
template <char T> struct JT;
#define PHX_JT(CH, NAME, CT)                                                                                  \
    template <> struct JT<CH> {                                                                               \
        using type = CT;                                                                                      \
        static CT call(JNIEnv* e, jobject o, jmethodID m, const jvalue* a) { return e->Call##NAME##MethodA(o, m, a); } \
        static CT nv(JNIEnv* e, jobject o, jclass c, jmethodID m, const jvalue* a) { return e->CallNonvirtual##NAME##MethodA(o, c, m, a); } \
        static CT st(JNIEnv* e, jclass c, jmethodID m, const jvalue* a) { return e->CallStatic##NAME##MethodA(c, m, a); } \
        static CT get(JNIEnv* e, jobject o, jfieldID f) { return e->Get##NAME##Field(o, f); }                 \
        static void set(JNIEnv* e, jobject o, jfieldID f, CT v) { e->Set##NAME##Field(o, f, v); }             \
        static CT sget(JNIEnv* e, jclass c, jfieldID f) { return e->GetStatic##NAME##Field(c, f); }           \
        static void sset(JNIEnv* e, jclass c, jfieldID f, CT v) { e->SetStatic##NAME##Field(c, f, v); }       \
    };
PHX_JT('L', Object, jobject)
PHX_JT('Z', Boolean, jboolean)
PHX_JT('B', Byte, jbyte)
PHX_JT('C', Char, jchar)
PHX_JT('S', Short, jshort)
PHX_JT('I', Int, jint)
PHX_JT('J', Long, jlong)
PHX_JT('F', Float, jfloat)
PHX_JT('D', Double, jdouble)
#undef PHX_JT

template <char T, class V>
void give_j(Call& c, V v) {
    if constexpr (T == 'L') c.ret(local_handle(v));
    else if constexpr (T == 'J') c.ret64(static_cast<std::uint64_t>(v));
    else if constexpr (T == 'F') c.retf(v);
    else if constexpr (T == 'D') c.retd(v);
    else c.ret(static_cast<std::uint32_t>(static_cast<std::int32_t>(v)));
}

template <char T>
typename JT<T>::type fetch_j(Call& c) {
    if constexpr (T == 'L') return host_ref(c.u32());
    else if constexpr (T == 'J') return static_cast<jlong>(c.u64());
    else if constexpr (T == 'F') return c.f32();
    else if constexpr (T == 'D') return c.f64();
    else return static_cast<typename JT<T>::type>(c.u32());
}

// Variadic arguments: float is promoted to double, small integers to int.
template <class Src>
void read_varargs(Src& s, const Member& m, jvalue* out) {
    for (std::size_t i = 0; i < m.args.size(); i++) {
        switch (m.args[i]) {
        case 'Z': out[i].z = static_cast<jboolean>(s.u32()); break;
        case 'B': out[i].b = static_cast<jbyte>(s.u32()); break;
        case 'C': out[i].c = static_cast<jchar>(s.u32()); break;
        case 'S': out[i].s = static_cast<jshort>(s.u32()); break;
        case 'I': out[i].i = static_cast<jint>(s.u32()); break;
        case 'J': out[i].j = static_cast<jlong>(s.u64()); break;
        case 'F': { std::uint64_t b = s.u64(); double d; std::memcpy(&d, &b, 8); out[i].f = static_cast<float>(d); break; }
        case 'D': { std::uint64_t b = s.u64(); std::memcpy(&out[i].d, &b, 8); break; }
        default: out[i].l = host_ref(s.u32()); break;
        }
    }
}

// A guest jvalue array: 8 bytes per element.
void read_jvalues(gaddr a, const Member& m, jvalue* out) {
    for (std::size_t i = 0; i < m.args.size(); i++) {
        gaddr p = a + static_cast<gaddr>(8 * i);
        switch (m.args[i]) {
        case 'Z': out[i].z = *gp<std::uint8_t>(p); break;
        case 'B': out[i].b = *gp<std::int8_t>(p); break;
        case 'C': std::memcpy(&out[i].c, g2h(p), 2); break;
        case 'S': std::memcpy(&out[i].s, g2h(p), 2); break;
        case 'I': out[i].i = static_cast<jint>(r32(p)); break;
        case 'J': std::memcpy(&out[i].j, g2h(p), 8); break;
        case 'F': std::memcpy(&out[i].f, g2h(p), 4); break;
        case 'D': std::memcpy(&out[i].d, g2h(p), 8); break;
        default: out[i].l = host_ref(r32(p)); break;
        }
    }
}

enum Kind { Virtual, Nonvirtual, Static };
enum Form { Dots, VList, Array };

template <Form F>
std::vector<jvalue> read_call_args(Call& c, const Member& m) {
    std::vector<jvalue> a(m.args.size() + 1);
    if constexpr (F == Dots) {
        read_varargs(c, m, a.data());
    } else if constexpr (F == VList) {
        VaList v{c.u32()};
        read_varargs(v, m, a.data());
    } else {
        read_jvalues(c.u32(), m, a.data());
    }
    return a;
}

template <char T, Kind K, Form F>
void h_call(Call& c) {
    c.u32();  // env
    jobject obj = host_ref(c.u32());
    jclass cls = K == Nonvirtual ? static_cast<jclass>(host_ref(c.u32())) : nullptr;
    const Member& m = member(c.u32());
    std::vector<jvalue> a = read_call_args<F>(c, m);
    JNIEnv* e = env();
    jmethodID id = static_cast<jmethodID>(m.id);
    if constexpr (T == 'V') {
        if constexpr (K == Static) e->CallStaticVoidMethodA(static_cast<jclass>(obj), id, a.data());
        else if constexpr (K == Nonvirtual) e->CallNonvirtualVoidMethodA(obj, cls, id, a.data());
        else e->CallVoidMethodA(obj, id, a.data());
    } else {
        typename JT<T>::type v;
        if constexpr (K == Static) v = JT<T>::st(e, static_cast<jclass>(obj), id, a.data());
        else if constexpr (K == Nonvirtual) v = JT<T>::nv(e, obj, cls, id, a.data());
        else v = JT<T>::call(e, obj, id, a.data());
        give_j<T>(c, v);
    }
}

template <Form F>
void h_new_object(Call& c) {
    c.u32();
    jclass cls = static_cast<jclass>(host_ref(c.u32()));
    const Member& m = member(c.u32());
    std::vector<jvalue> a = read_call_args<F>(c, m);
    c.ret(local_handle(env()->NewObjectA(cls, static_cast<jmethodID>(m.id), a.data())));
}

template <char T>
void h_get_field(Call& c) {
    c.u32();
    jobject o = host_ref(c.u32());
    const Member& m = member(c.u32());
    give_j<T>(c, JT<T>::get(env(), o, static_cast<jfieldID>(m.id)));
}
template <char T>
void h_set_field(Call& c) {
    c.u32();
    jobject o = host_ref(c.u32());
    const Member& m = member(c.u32());
    auto v = fetch_j<T>(c);
    JT<T>::set(env(), o, static_cast<jfieldID>(m.id), v);
}
template <char T>
void h_get_static(Call& c) {
    c.u32();
    jclass cls = static_cast<jclass>(host_ref(c.u32()));
    const Member& m = member(c.u32());
    give_j<T>(c, JT<T>::sget(env(), cls, static_cast<jfieldID>(m.id)));
}
template <char T>
void h_set_static(Call& c) {
    c.u32();
    jclass cls = static_cast<jclass>(host_ref(c.u32()));
    const Member& m = member(c.u32());
    auto v = fetch_j<T>(c);
    JT<T>::sset(env(), cls, static_cast<jfieldID>(m.id), v);
}

// ---- primitive arrays ----
template <char T> struct JA;
#define PHX_JA(CH, NAME, CT)                                                                                  \
    template <> struct JA<CH> {                                                                               \
        using type = CT;                                                                                      \
        static jarray make(JNIEnv* e, jsize n) { return e->New##NAME##Array(n); }                             \
        static void get(JNIEnv* e, jarray a, jsize s, jsize n, CT* b) { e->Get##NAME##ArrayRegion(static_cast<CT##Array>(a), s, n, b); } \
        static void set(JNIEnv* e, jarray a, jsize s, jsize n, const CT* b) { e->Set##NAME##ArrayRegion(static_cast<CT##Array>(a), s, n, b); } \
    };
PHX_JA('Z', Boolean, jboolean)
PHX_JA('B', Byte, jbyte)
PHX_JA('C', Char, jchar)
PHX_JA('S', Short, jshort)
PHX_JA('I', Int, jint)
PHX_JA('J', Long, jlong)
PHX_JA('F', Float, jfloat)
PHX_JA('D', Double, jdouble)
#undef PHX_JA

template <char T>
void h_new_array(Call& c) { c.u32(); jsize n = c.i32(); c.ret(local_handle(JA<T>::make(env(), n))); }

template <char T>
void h_get_elements(Call& c) {
    c.u32();
    jarray a = static_cast<jarray>(host_ref(c.u32()));
    gaddr is_copy = c.ptr();
    JNIEnv* e = env();
    jsize n = e->GetArrayLength(a);
    gaddr buf = galloc(n > 0 ? n * sizeof(typename JA<T>::type) : 1);
    JA<T>::get(e, a, 0, n, gp<typename JA<T>::type>(buf));
    if (is_copy) *gp<std::uint8_t>(is_copy) = JNI_TRUE;
    c.ret(buf);
}

template <char T>
void h_release_elements(Call& c) {
    c.u32();
    jarray a = static_cast<jarray>(host_ref(c.u32()));
    gaddr buf = c.ptr();
    jint mode = c.i32();
    JNIEnv* e = env();
    if (mode != JNI_ABORT) JA<T>::set(e, a, 0, e->GetArrayLength(a), gp<typename JA<T>::type>(buf));
    if (mode != JNI_COMMIT) gfree(buf);
}

template <char T>
void h_get_region(Call& c) {
    c.u32();
    jarray a = static_cast<jarray>(host_ref(c.u32()));
    jsize start = c.i32(), n = c.i32();
    gaddr buf = c.ptr();
    JA<T>::get(env(), a, start, n, gp<typename JA<T>::type>(buf));
}

template <char T>
void h_set_region(Call& c) {
    c.u32();
    jarray a = static_cast<jarray>(host_ref(c.u32()));
    jsize start = c.i32(), n = c.i32();
    gaddr buf = c.ptr();
    JA<T>::set(env(), a, start, n, gp<typename JA<T>::type>(buf));
}

// Element letter of a primitive array, from its class name ("[B" -> 'B').
char array_letter(JNIEnv* e, jarray a) {
    jclass cls = e->GetObjectClass(a);
    jclass cls_cls = e->GetObjectClass(cls);
    jmethodID get_name = e->GetMethodID(cls_cls, "getName", "()Ljava/lang/String;");
    auto name = static_cast<jstring>(e->CallObjectMethod(cls, get_name));
    const char* s = e->GetStringUTFChars(name, nullptr);
    char t = s[0] == '[' ? s[1] : '?';
    e->ReleaseStringUTFChars(name, s);
    e->DeleteLocalRef(name);
    e->DeleteLocalRef(cls_cls);
    e->DeleteLocalRef(cls);
    return t;
}
std::size_t letter_size(char t) {
    switch (t) {
    case 'Z': case 'B': return 1;
    case 'C': case 'S': return 2;
    case 'I': case 'F': return 4;
    case 'J': case 'D': return 8;
    default: fatal("GetPrimitiveArrayCritical on a non-primitive array");
    }
}

// ---- handlers ----
void h_get_version(Call& c) { c.ret(JNI_VERSION_1_6); }
void h_find_class(Call& c) {
    c.u32();
    const char* name = c.str();
    jclass cls = env()->FindClass(name);
    if (!cls) log(Level::Warn, "the game looked up missing Java class %s", name);
    c.ret(local_handle(cls));
}
void h_get_superclass(Call& c) { c.u32(); c.ret(local_handle(env()->GetSuperclass(static_cast<jclass>(host_ref(c.u32()))))); }
void h_is_assignable(Call& c) {
    c.u32(); auto a = static_cast<jclass>(host_ref(c.u32())); auto b = static_cast<jclass>(host_ref(c.u32()));
    c.ret(env()->IsAssignableFrom(a, b));
}
void h_throw(Call& c) { c.u32(); c.ret(static_cast<std::uint32_t>(env()->Throw(static_cast<jthrowable>(host_ref(c.u32()))))); }
void h_throw_new(Call& c) { c.u32(); auto cls = static_cast<jclass>(host_ref(c.u32())); const char* msg = c.str(); c.ret(static_cast<std::uint32_t>(env()->ThrowNew(cls, msg))); }
void h_exception_occurred(Call& c) { c.ret(local_handle(env()->ExceptionOccurred())); }
void h_exception_describe(Call& c) { env()->ExceptionDescribe(); }
void h_exception_clear(Call& c) { env()->ExceptionClear(); }
void h_exception_check(Call& c) { c.ret(env()->ExceptionCheck()); }
[[noreturn]] void h_fatal_error(Call& c) { c.u32(); fatal("game JNI FatalError: %s", c.str()); }

void h_push_frame(Call& c) {
    c.u32();
    jint cap = c.i32();
    jint r = env()->PushLocalFrame(cap);
    if (r == 0) t_frames.push_back(t_locals.size());
    c.ret(static_cast<std::uint32_t>(r));
}
void h_pop_frame(Call& c) {
    c.u32();
    jobject result = host_ref(c.u32());
    jobject kept = env()->PopLocalFrame(result);
    if (!t_frames.empty()) {
        t_locals.resize(t_frames.back());
        t_frames.pop_back();
    }
    c.ret(local_handle(kept));
}
void h_new_global(Call& c) {
    c.u32();
    jobject o = host_ref(c.u32());
    c.ret(o ? add_global(g_globals, g_free_globals, env()->NewGlobalRef(o), 2) : 0);
}
void h_delete_global(Call& c) {
    c.u32();
    std::uint32_t h = c.u32();
    if ((h & 3) != 2) return;
    if (jobject o = take_global(g_globals, g_free_globals, h)) env()->DeleteGlobalRef(o);
}
void h_new_weak(Call& c) {
    c.u32();
    jobject o = host_ref(c.u32());
    c.ret(o ? add_global(g_weaks, g_free_weaks, env()->NewWeakGlobalRef(o), 3) : 0);
}
void h_delete_weak(Call& c) {
    c.u32();
    std::uint32_t h = c.u32();
    if ((h & 3) != 3) return;
    if (jobject o = take_global(g_weaks, g_free_weaks, h)) env()->DeleteWeakGlobalRef(static_cast<jweak>(o));
}
void h_delete_local(Call& c) {
    c.u32();
    std::uint32_t h = c.u32();
    if ((h & 3) != 1) return;
    std::uint32_t i = h >> 2;
    if (i >= t_locals.size() || !t_locals[i]) return;
    env()->DeleteLocalRef(t_locals[i]);
    t_locals[i] = nullptr;
    while (t_locals.size() > 1 && !t_locals.back() &&
           (t_frames.empty() || t_locals.size() > t_frames.back())) {
        t_locals.pop_back();
    }
}
void h_new_local(Call& c) { c.u32(); c.ret(local_handle(env()->NewLocalRef(host_ref(c.u32())))); }
void h_is_same(Call& c) { c.u32(); jobject a = host_ref(c.u32()); jobject b = host_ref(c.u32()); c.ret(env()->IsSameObject(a, b)); }
void h_ensure_capacity(Call& c) { c.u32(); c.ret(static_cast<std::uint32_t>(env()->EnsureLocalCapacity(c.i32()))); }
void h_alloc_object(Call& c) { c.u32(); c.ret(local_handle(env()->AllocObject(static_cast<jclass>(host_ref(c.u32()))))); }
void h_get_object_class(Call& c) { c.u32(); c.ret(local_handle(env()->GetObjectClass(host_ref(c.u32())))); }
void h_is_instance_of(Call& c) { c.u32(); jobject o = host_ref(c.u32()); auto cls = static_cast<jclass>(host_ref(c.u32())); c.ret(env()->IsInstanceOf(o, cls)); }

template <bool Static>
void h_get_method_id(Call& c) {
    c.u32();
    auto cls = static_cast<jclass>(host_ref(c.u32()));
    const char* name = c.str();
    const char* sig = c.str();
    JNIEnv* e = env();
    jmethodID id = Static ? e->GetStaticMethodID(cls, name, sig) : e->GetMethodID(cls, name, sig);
    if (!id) log(Level::Warn, "the game looked up missing Java method %s%s", name, sig);
    c.ret(member_id(id, sig));
}
template <bool Static>
void h_get_field_id(Call& c) {
    c.u32();
    auto cls = static_cast<jclass>(host_ref(c.u32()));
    const char* name = c.str();
    const char* sig = c.str();
    JNIEnv* e = env();
    jfieldID id = Static ? e->GetStaticFieldID(cls, name, sig) : e->GetFieldID(cls, name, sig);
    if (!id) log(Level::Warn, "the game looked up missing Java field %s %s", name, sig);
    c.ret(member_id(id, sig));
}

void h_new_string(Call& c) {
    c.u32();
    const jchar* s = c.p<const jchar>();
    jsize n = c.i32();
    c.ret(local_handle(env()->NewString(s, n)));
}
void h_string_length(Call& c) { c.u32(); c.ret(static_cast<std::uint32_t>(env()->GetStringLength(static_cast<jstring>(host_ref(c.u32()))))); }
void h_string_chars(Call& c) {
    c.u32();
    auto s = static_cast<jstring>(host_ref(c.u32()));
    gaddr is_copy = c.ptr();
    JNIEnv* e = env();
    jsize n = e->GetStringLength(s);
    gaddr buf = galloc((n + 1) * 2);
    e->GetStringRegion(s, 0, n, gp<jchar>(buf));
    gp<jchar>(buf)[n] = 0;
    if (is_copy) *gp<std::uint8_t>(is_copy) = JNI_TRUE;
    c.ret(buf);
}
void h_release_chars(Call& c) { c.u32(); c.u32(); gfree(c.ptr()); }
void h_new_string_utf(Call& c) { c.u32(); const char* s = c.str(); c.ret(s ? local_handle(env()->NewStringUTF(s)) : 0); }
void h_string_utf_length(Call& c) { c.u32(); c.ret(static_cast<std::uint32_t>(env()->GetStringUTFLength(static_cast<jstring>(host_ref(c.u32()))))); }
void h_string_utf_chars(Call& c) {
    c.u32();
    auto s = static_cast<jstring>(host_ref(c.u32()));
    gaddr is_copy = c.ptr();
    JNIEnv* e = env();
    const char* host = e->GetStringUTFChars(s, nullptr);
    if (!host) { c.ret(0); return; }
    gaddr copy = gstrdup(host);
    e->ReleaseStringUTFChars(s, host);
    if (is_copy) *gp<std::uint8_t>(is_copy) = JNI_TRUE;
    c.ret(copy);
}
void h_string_region(Call& c) {
    c.u32();
    auto s = static_cast<jstring>(host_ref(c.u32()));
    jsize start = c.i32(), n = c.i32();
    env()->GetStringRegion(s, start, n, c.p<jchar>());
}
void h_string_utf_region(Call& c) {
    c.u32();
    auto s = static_cast<jstring>(host_ref(c.u32()));
    jsize start = c.i32(), n = c.i32();
    env()->GetStringUTFRegion(s, start, n, c.p<char>());
}

void h_array_length(Call& c) { c.u32(); c.ret(static_cast<std::uint32_t>(env()->GetArrayLength(static_cast<jarray>(host_ref(c.u32()))))); }
void h_new_object_array(Call& c) {
    c.u32();
    jsize n = c.i32();
    auto cls = static_cast<jclass>(host_ref(c.u32()));
    jobject init = host_ref(c.u32());
    c.ret(local_handle(env()->NewObjectArray(n, cls, init)));
}
void h_get_object_element(Call& c) {
    c.u32();
    auto a = static_cast<jobjectArray>(host_ref(c.u32()));
    jsize i = c.i32();
    c.ret(local_handle(env()->GetObjectArrayElement(a, i)));
}
void h_set_object_element(Call& c) {
    c.u32();
    auto a = static_cast<jobjectArray>(host_ref(c.u32()));
    jsize i = c.i32();
    jobject v = host_ref(c.u32());
    env()->SetObjectArrayElement(a, i, v);
}
void h_array_critical(Call& c) {
    c.u32();
    auto a = static_cast<jarray>(host_ref(c.u32()));
    gaddr is_copy = c.ptr();
    JNIEnv* e = env();
    std::size_t bytes = static_cast<std::size_t>(e->GetArrayLength(a)) * letter_size(array_letter(e, a));
    gaddr buf = galloc(bytes ? bytes : 1);
    void* host = e->GetPrimitiveArrayCritical(a, nullptr);
    std::memcpy(g2h(buf), host, bytes);
    e->ReleasePrimitiveArrayCritical(a, host, JNI_ABORT);
    if (is_copy) *gp<std::uint8_t>(is_copy) = JNI_TRUE;
    c.ret(buf);
}
void h_release_array_critical(Call& c) {
    c.u32();
    auto a = static_cast<jarray>(host_ref(c.u32()));
    gaddr buf = c.ptr();
    jint mode = c.i32();
    JNIEnv* e = env();
    if (mode != JNI_ABORT) {
        std::size_t bytes = static_cast<std::size_t>(e->GetArrayLength(a)) * letter_size(array_letter(e, a));
        void* host = e->GetPrimitiveArrayCritical(a, nullptr);
        std::memcpy(host, g2h(buf), bytes);
        e->ReleasePrimitiveArrayCritical(a, host, 0);
    }
    if (mode != JNI_COMMIT) gfree(buf);
}

void h_monitor_enter(Call& c) { c.u32(); c.ret(static_cast<std::uint32_t>(env()->MonitorEnter(host_ref(c.u32())))); }
void h_monitor_exit(Call& c) { c.u32(); c.ret(static_cast<std::uint32_t>(env()->MonitorExit(host_ref(c.u32())))); }
void h_get_java_vm(Call& c) { c.u32(); w32(c.ptr(), g_gvm); c.ret(JNI_OK); }
void h_ref_type(Call& c) { c.u32(); c.ret(static_cast<std::uint32_t>(env()->GetObjectRefType(host_ref(c.u32())))); }
[[noreturn]] void h_register_natives(Call& c) { fatal("the game called JNI RegisterNatives, which the translator does not support"); }

// ---- JavaVM ----
void h_vm_get_env(Call& c) {
    c.u32();
    gaddr out = c.ptr();
    if (!t_env && g_vm->GetEnv(reinterpret_cast<void**>(&t_env), JNI_VERSION_1_6) != JNI_OK) {
        t_env = nullptr;
        w32(out, 0);
        c.ret(static_cast<std::uint32_t>(JNI_EDETACHED));
        return;
    }
    w32(out, g_genv);
    c.ret(JNI_OK);
}
template <bool Daemon>
void h_vm_attach(Call& c) {
    c.u32();
    gaddr out = c.ptr();
    gaddr args = c.ptr();
    JavaVMAttachArgs host_args{JNI_VERSION_1_6, nullptr, nullptr};
    if (args && r32(args + 4)) host_args.name = const_cast<char*>(gstr(r32(args + 4)));
    JNIEnv* e = nullptr;
#ifdef __ANDROID__
    using EnvOut = JNIEnv**;  // Android's jni.h types the out parameter; OpenJDK's uses void**
#else
    using EnvOut = void**;
#endif
    auto out_env = reinterpret_cast<EnvOut>(&e);
    jint r = Daemon ? g_vm->AttachCurrentThreadAsDaemon(out_env, &host_args) : g_vm->AttachCurrentThread(out_env, &host_args);
    if (r == JNI_OK) t_env = e;
    w32(out, r == JNI_OK ? g_genv : 0);
    c.ret(static_cast<std::uint32_t>(r));
}
void h_vm_detach(Call& c) {
    jint r = g_vm->DetachCurrentThread();
    t_env = nullptr;
    t_locals.assign(1, nullptr);
    t_frames.clear();
    c.ret(static_cast<std::uint32_t>(r));
}
void h_vm_destroy(Call& c) { c.ret(static_cast<std::uint32_t>(JNI_ERR)); }

#define PHX_CALLS(CH, NAME)                                                                                   \
    {"JNI::Call" NAME "Method", h_call<CH, Virtual, Dots>}, {"JNI::Call" NAME "MethodV", h_call<CH, Virtual, VList>}, \
    {"JNI::Call" NAME "MethodA", h_call<CH, Virtual, Array>},                                                 \
    {"JNI::CallNonvirtual" NAME "Method", h_call<CH, Nonvirtual, Dots>},                                      \
    {"JNI::CallNonvirtual" NAME "MethodV", h_call<CH, Nonvirtual, VList>},                                    \
    {"JNI::CallNonvirtual" NAME "MethodA", h_call<CH, Nonvirtual, Array>},                                    \
    {"JNI::CallStatic" NAME "Method", h_call<CH, Static, Dots>},                                              \
    {"JNI::CallStatic" NAME "MethodV", h_call<CH, Static, VList>},                                            \
    {"JNI::CallStatic" NAME "MethodA", h_call<CH, Static, Array>}
#define PHX_FIELDS(CH, NAME)                                                                                  \
    {"JNI::Get" NAME "Field", h_get_field<CH>}, {"JNI::Set" NAME "Field", h_set_field<CH>},                   \
    {"JNI::GetStatic" NAME "Field", h_get_static<CH>}, {"JNI::SetStatic" NAME "Field", h_set_static<CH>}
#define PHX_ARRAYS(CH, NAME)                                                                                  \
    {"JNI::New" NAME "Array", h_new_array<CH>}, {"JNI::Get" NAME "ArrayElements", h_get_elements<CH>},        \
    {"JNI::Release" NAME "ArrayElements", h_release_elements<CH>},                                            \
    {"JNI::Get" NAME "ArrayRegion", h_get_region<CH>}, {"JNI::Set" NAME "ArrayRegion", h_set_region<CH>}

Registrar reg({
    PHX_CALLS('L', "Object"), PHX_CALLS('Z', "Boolean"), PHX_CALLS('B', "Byte"), PHX_CALLS('C', "Char"),
    PHX_CALLS('S', "Short"), PHX_CALLS('I', "Int"), PHX_CALLS('J', "Long"), PHX_CALLS('F', "Float"),
    PHX_CALLS('D', "Double"), PHX_CALLS('V', "Void"),
    PHX_FIELDS('L', "Object"), PHX_FIELDS('Z', "Boolean"), PHX_FIELDS('B', "Byte"), PHX_FIELDS('C', "Char"),
    PHX_FIELDS('S', "Short"), PHX_FIELDS('I', "Int"), PHX_FIELDS('J', "Long"), PHX_FIELDS('F', "Float"),
    PHX_FIELDS('D', "Double"),
    PHX_ARRAYS('Z', "Boolean"), PHX_ARRAYS('B', "Byte"), PHX_ARRAYS('C', "Char"), PHX_ARRAYS('S', "Short"),
    PHX_ARRAYS('I', "Int"), PHX_ARRAYS('J', "Long"), PHX_ARRAYS('F', "Float"), PHX_ARRAYS('D', "Double"),
    {"JNI::NewObject", h_new_object<Dots>}, {"JNI::NewObjectV", h_new_object<VList>},
    {"JNI::NewObjectA", h_new_object<Array>},
    {"JNI::GetVersion", h_get_version}, {"JNI::FindClass", h_find_class}, {"JNI::GetSuperclass", h_get_superclass},
    {"JNI::IsAssignableFrom", h_is_assignable}, {"JNI::Throw", h_throw}, {"JNI::ThrowNew", h_throw_new},
    {"JNI::ExceptionOccurred", h_exception_occurred}, {"JNI::ExceptionDescribe", h_exception_describe},
    {"JNI::ExceptionClear", h_exception_clear}, {"JNI::ExceptionCheck", h_exception_check},
    {"JNI::FatalError", h_fatal_error}, {"JNI::PushLocalFrame", h_push_frame}, {"JNI::PopLocalFrame", h_pop_frame},
    {"JNI::NewGlobalRef", h_new_global}, {"JNI::DeleteGlobalRef", h_delete_global},
    {"JNI::NewWeakGlobalRef", h_new_weak}, {"JNI::DeleteWeakGlobalRef", h_delete_weak},
    {"JNI::DeleteLocalRef", h_delete_local}, {"JNI::NewLocalRef", h_new_local}, {"JNI::IsSameObject", h_is_same},
    {"JNI::EnsureLocalCapacity", h_ensure_capacity}, {"JNI::AllocObject", h_alloc_object},
    {"JNI::GetObjectClass", h_get_object_class}, {"JNI::IsInstanceOf", h_is_instance_of},
    {"JNI::GetMethodID", h_get_method_id<false>}, {"JNI::GetStaticMethodID", h_get_method_id<true>},
    {"JNI::GetFieldID", h_get_field_id<false>}, {"JNI::GetStaticFieldID", h_get_field_id<true>},
    {"JNI::NewString", h_new_string}, {"JNI::GetStringLength", h_string_length},
    {"JNI::GetStringChars", h_string_chars}, {"JNI::ReleaseStringChars", h_release_chars},
    {"JNI::GetStringCritical", h_string_chars}, {"JNI::ReleaseStringCritical", h_release_chars},
    {"JNI::NewStringUTF", h_new_string_utf}, {"JNI::GetStringUTFLength", h_string_utf_length},
    {"JNI::GetStringUTFChars", h_string_utf_chars}, {"JNI::ReleaseStringUTFChars", h_release_chars},
    {"JNI::GetStringRegion", h_string_region}, {"JNI::GetStringUTFRegion", h_string_utf_region},
    {"JNI::GetArrayLength", h_array_length}, {"JNI::NewObjectArray", h_new_object_array},
    {"JNI::GetObjectArrayElement", h_get_object_element}, {"JNI::SetObjectArrayElement", h_set_object_element},
    {"JNI::GetPrimitiveArrayCritical", h_array_critical},
    {"JNI::ReleasePrimitiveArrayCritical", h_release_array_critical},
    {"JNI::MonitorEnter", h_monitor_enter}, {"JNI::MonitorExit", h_monitor_exit},
    {"JNI::GetJavaVM", h_get_java_vm}, {"JNI::GetObjectRefType", h_ref_type},
    {"JNI::RegisterNatives", h_register_natives},
    {"JavaVM::GetEnv", h_vm_get_env}, {"JavaVM::AttachCurrentThread", h_vm_attach<false>},
    {"JavaVM::AttachCurrentThreadAsDaemon", h_vm_attach<true>}, {"JavaVM::DetachCurrentThread", h_vm_detach},
    {"JavaVM::DestroyJavaVM", h_vm_destroy},
});

gaddr build_table(const char* const* names, std::size_t n, const char* prefix) {
    gaddr table = lowalloc(n * 4, 4);
    for (std::size_t i = 0; i < n; i++) {
        std::string name = names[i];
        w32(table + static_cast<gaddr>(i * 4), name == "reserved" ? 0 : import_function((prefix + name).c_str()));
    }
    gaddr object = lowalloc(4, 4);
    w32(object, table);
    return object;
}

}  // namespace

void jni_init(JavaVM* vm) {
    g_vm = vm;
    g_genv = build_table(kEnvNames, sizeof(kEnvNames) / sizeof(kEnvNames[0]), "JNI::");
    g_gvm = build_table(kVmNames, sizeof(kVmNames) / sizeof(kVmNames[0]), "JavaVM::");
}

gaddr guest_env() { return g_genv; }
gaddr guest_vm() { return g_gvm; }

std::uint32_t local_handle(jobject o) {
    if (!o) return 0;
    t_locals.push_back(o);
    return (static_cast<std::uint32_t>(t_locals.size() - 1) << 2) | 1;
}

jobject host_ref(std::uint32_t h) {
    if (!h) return nullptr;
    std::uint32_t i = h >> 2;
    switch (h & 3) {
    case 1:
        if (i < t_locals.size() && t_locals[i]) return t_locals[i];
        fatal("the game used a dead JNI local reference %08x", h);
    case 2: case 3: {
        std::lock_guard<std::mutex> lock(g_ref_mu);
        auto& table = (h & 3) == 2 ? g_globals : g_weaks;
        if (i < table.size() && table[i]) return table[i];
        fatal("the game used a deleted JNI global reference %08x", h);
    }
    default:
        fatal("the game passed %08x as a JNI reference", h);
    }
}

NativeFrame::NativeFrame(JNIEnv* env) : saved_env_(t_env), saved_locals_(t_locals.size()) { t_env = env; }

NativeFrame::~NativeFrame() {
    t_locals.resize(saved_locals_);  // the host drops its local references when the native call returns
    t_env = saved_env_;
}

}  // namespace phx
