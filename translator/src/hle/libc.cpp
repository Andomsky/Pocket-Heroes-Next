// libc: memory, strings, number conversion, stdlib, ctype tables, setjmp/longjmp, dl*, C++ runtime hooks.
#include <dlfcn.h>
#include <strings.h>

#include <dynarmic/interface/A32/a32.h>

#include <cctype>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <random>
#include <string>
#include <unordered_map>

#include "../cpu.h"
#include "../imports.h"
#include "../log.h"
#include "hle.h"

namespace phx {

namespace {

gaddr g_lib_start = 0, g_lib_end = 0, g_exidx = 0;
std::uint32_t g_exidx_count = 0;

gaddr ret_ptr(const char* host) { return host ? h2g(host) : 0; }

// ---- data imports ----

gaddr make_stack_guard() {
    gaddr a = lowalloc(4, 4);
    std::random_device rd;
    w32(a, rd() | 0xFF);  // never all-zero bytes at the bottom, like bionic
    return a;
}

gaddr make_sF() {
    // bionic's FILE is 84 bytes on 32-bit ARM; only the addresses matter to us.
    gaddr a = lowalloc(3 * 84, 8);
    std::memset(g2h(a), 0, 3 * 84);
    return a;
}

// Old bionic (OpenBSD <ctype.h>) exports _ctype_, _tolower_tab_ and _toupper_tab_ as *pointers* to the
// tables ("extern const char* _ctype_"); the game's isspace() and tolower() load the pointer, then index it.
gaddr pointer_to(gaddr table) {
    gaddr var = lowalloc(4, 4);
    w32(var, table);
    return var;
}

gaddr make_ctype() {
    // BSD-style table: index c + 1, entry 0 is EOF.
    enum { U = 0x01, L = 0x02, N = 0x04, S = 0x08, P = 0x10, C = 0x20, X = 0x40, B = 0x80 };
    gaddr a = lowalloc(1 + 256, 4);
    auto* t = gp<std::uint8_t>(a);
    t[0] = 0;
    for (int c = 0; c < 256; c++) {
        std::uint8_t v = 0;
        if (c < 128) {
            if (std::isupper(c)) v |= U;
            if (std::islower(c)) v |= L;
            if (std::isdigit(c)) v |= N;
            if (std::isspace(c)) v |= S;
            if (std::ispunct(c)) v |= P;
            if (std::iscntrl(c)) v |= C;
            if (std::isxdigit(c)) v |= X;
            if (c == ' ') v |= B;
        }
        t[c + 1] = v;
    }
    return pointer_to(a);
}

gaddr make_case_table(bool lower) {
    gaddr a = lowalloc((1 + 256) * 2, 4);
    auto* t = gp<std::int16_t>(a);
    t[0] = -1;
    for (int c = 0; c < 256; c++) t[c + 1] = static_cast<std::int16_t>(c < 128 ? (lower ? std::tolower(c) : std::toupper(c)) : c);
    return pointer_to(a);
}

gaddr make_word() { gaddr a = lowalloc(4, 4); w32(a, 0); return a; }
gaddr make_optind() { gaddr a = lowalloc(4, 4); w32(a, 1); return a; }

// ---- strings ----

void h_strchr(Call& c) { const char* s = c.str(); int ch = c.i32(); c.ret(ret_ptr(std::strchr(s, ch))); }
void h_strrchr(Call& c) { const char* s = c.str(); int ch = c.i32(); c.ret(ret_ptr(std::strrchr(s, ch))); }
void h_strstr(Call& c) { const char* s = c.str(); const char* n = c.str(); c.ret(ret_ptr(std::strstr(s, n))); }
void h_strpbrk(Call& c) { const char* s = c.str(); const char* n = c.str(); c.ret(ret_ptr(std::strpbrk(s, n))); }
void h_memchr(Call& c) {
    const void* s = c.p<const void>(); int ch = c.i32(); std::uint32_t n = c.u32();
    const void* r = n ? std::memchr(s, ch, n) : nullptr;
    c.ret(r ? h2g(r) : 0);
}
void h_memrchr(Call& c) {
    const void* s = c.p<const void>(); int ch = c.i32(); std::uint32_t n = c.u32();
    const void* r = n ? ::memrchr(s, ch, n) : nullptr;
    c.ret(r ? h2g(r) : 0);
}
void h_memmem(Call& c) {
    const void* h = c.p<const void>(); std::uint32_t hl = c.u32(); const void* n = c.p<const void>(); std::uint32_t nl = c.u32();
    const void* r = ::memmem(h, hl, n, nl);
    c.ret(r ? h2g(r) : 0);
}
void h_strdup(Call& c) { const char* s = c.str(); c.ret(s ? gstrdup(s) : 0); }
void h_strtok_r(Call& c) {
    gaddr s = c.ptr(); const char* delim = c.str(); gaddr save = c.ptr();
    char* host_save = r32(save) ? gp<char>(r32(save)) : nullptr;
    char* r = ::strtok_r(s ? gp<char>(s) : nullptr, delim, &host_save);
    w32(save, host_save ? h2g(host_save) : 0);
    c.ret(r ? h2g(r) : 0);
}
void h_strerror(Call& c) { c.ret(thread_string(0, std::strerror(c.i32()))); }
void h_strerror_r(Call& c) {
    int e = c.i32(); char* buf = c.p<char>(); std::uint32_t n = c.u32();
    if (!n) { c.ret(ERANGE); return; }
    std::snprintf(buf, n, "%s", std::strerror(e));
    c.ret(0);
}
void h_basename(Call& c) {
    const char* path = c.str();
    std::string s = path ? path : "";
    while (s.size() > 1 && s.back() == '/') s.pop_back();
    auto slash = s.rfind('/');
    std::string b = s.empty() ? "." : (slash == std::string::npos || s == "/" ? s : s.substr(slash + 1));
    c.ret(thread_string(1, b.c_str()));
}

// ---- numbers ----

void h_strtol(Call& c) {
    gaddr s = c.ptr(); gaddr endp = c.ptr(); int base = c.i32();
    char* end;
    long long v = std::strtoll(gstr(s), &end, base);
    if (v > INT32_MAX) { v = INT32_MAX; errno = ERANGE; }
    if (v < INT32_MIN) { v = INT32_MIN; errno = ERANGE; }
    if (endp) w32(endp, s + static_cast<gaddr>(end - gstr(s)));
    c.ret(static_cast<std::uint32_t>(v));
}
void h_strtoul(Call& c) {
    gaddr s = c.ptr(); gaddr endp = c.ptr(); int base = c.i32();
    char* end;
    const char* str = gstr(s);
    const char* q = str;
    while (std::isspace(static_cast<unsigned char>(*q))) q++;
    bool neg = *q == '-';
    unsigned long long v = std::strtoull(str, &end, base);
    if (!neg && v > UINT32_MAX) { v = UINT32_MAX; errno = ERANGE; }
    if (endp) w32(endp, s + static_cast<gaddr>(end - str));
    c.ret(static_cast<std::uint32_t>(v));
}
void h_strtoll(Call& c) {
    gaddr s = c.ptr(); gaddr endp = c.ptr(); int base = c.i32();
    char* end;
    long long v = std::strtoll(gstr(s), &end, base);
    if (endp) w32(endp, s + static_cast<gaddr>(end - gstr(s)));
    c.ret64(static_cast<std::uint64_t>(v));
}
void h_strtod(Call& c) {
    gaddr s = c.ptr(); gaddr endp = c.ptr();
    char* end;
    double v = std::strtod(gstr(s), &end);
    if (endp) w32(endp, s + static_cast<gaddr>(end - gstr(s)));
    c.retd(v);
}
void h_atoi(Call& c) { c.ret(static_cast<std::uint32_t>(std::atoi(c.str()))); }
void h_atoll(Call& c) { c.ret64(static_cast<std::uint64_t>(std::atoll(c.str()))); }

// ---- stdlib ----

void h_malloc(Call& c) { c.ret(galloc(c.u32())); }
void h_free(Call& c) { gfree(c.ptr()); }
void h_calloc(Call& c) { std::uint32_t n = c.u32(), s = c.u32(); c.ret(gcalloc(n, s)); }
void h_realloc(Call& c) { gaddr p = c.ptr(); std::uint32_t s = c.u32(); c.ret(grealloc(p, s)); }

thread_local gaddr t_cmp = 0;
int host_cmp(const void* a, const void* b) {
    return static_cast<int>(static_cast<std::uint32_t>(call_guest(t_cmp, {h2g(a), h2g(b)})));
}
void h_qsort(Call& c) {
    gaddr base = c.ptr(); std::uint32_t n = c.u32(), size = c.u32(); gaddr cmp = c.ptr();
    gaddr saved = t_cmp;
    t_cmp = cmp;
    std::qsort(g2h(base), n, size, host_cmp);
    t_cmp = saved;
}
void h_bsearch(Call& c) {
    gaddr key = c.ptr(), base = c.ptr(); std::uint32_t n = c.u32(), size = c.u32(); gaddr cmp = c.ptr();
    gaddr saved = t_cmp;
    t_cmp = cmp;
    void* r = std::bsearch(g2h(key), g2h(base), n, size, host_cmp);
    t_cmp = saved;
    c.ret(r ? h2g(r) : 0);
}

std::mutex env_mu;
std::unordered_map<std::string, std::pair<std::string, gaddr>> env_cache;
void h_getenv(Call& c) {
    const char* name = c.str();
    const char* v = name ? std::getenv(name) : nullptr;
    if (!v) { c.ret(0); return; }
    std::lock_guard<std::mutex> lock(env_mu);
    auto& e = env_cache[name];
    if (!e.second || e.first != v) { e.first = v; e.second = gstrdup(v); }  // old copies stay valid
    c.ret(e.second);
}

void h_exit(Call& c) {
    int code = c.i32();
    static char buf[4096];
    int n = std::snprintf(buf, sizeof buf, "game called exit(%d)\n", code);
    guest_where(buf + n, sizeof buf - n);
    log_line(Level::Warn, "PocketHeroesNext", buf);
    last_words(buf);
    std::exit(code);
}
[[noreturn]] void h_abort(Call& c) { fatal("game called abort()"); }
[[noreturn]] void h_stack_chk_fail(Call& c) { fatal("stack corruption detected in the game (lr=%08x)", c.lr()); }
[[noreturn]] void h_assert2(Call& c) {
    const char* file = c.str(); int line = c.i32(); const char* fn = c.str(); const char* msg = c.str();
    fatal("assertion failed in the game: %s:%d %s: %s", file, line, fn, msg);
}
void h_cxa_atexit(Call& c) { c.ret(0); }  // the process is never torn down normally on Android
void h_cxa_finalize(Call& c) {}

void h_errno(Call& c) { c.ret(self().errno_addr); }

void h_unwind_find_exidx(Call& c) {
    gaddr pc = c.ptr(); gaddr count = c.ptr();
    if (pc >= g_lib_start && pc < g_lib_end) {
        if (count) w32(count, g_exidx_count);
        c.ret(g_exidx);
    } else {
        if (count) w32(count, 0);
        c.ret(0);
    }
}

// ---- setjmp / longjmp ----
// jmp_buf layout (ours): magic, r4-r11, sp, lr, then d8-d15 as 16 words.
constexpr std::uint32_t kJmpMagic = 0x504A4D50;

void save_context(Call& c, gaddr buf) {
    auto& ext = c.jit.ExtRegs();
    w32(buf, kJmpMagic);
    for (int i = 4; i <= 11; i++) w32(buf + 4 * (i - 3), c.r[i]);
    w32(buf + 36, c.r[13]);
    w32(buf + 40, c.r[14]);
    for (int i = 0; i < 16; i++) w32(buf + 44 + 4 * i, ext[16 + i]);
}
void h_setjmp(Call& c) { save_context(c, c.ptr()); c.ret(0); }
void h_sigsetjmp(Call& c) { save_context(c, c.ptr()); c.ret(0); }
void h_longjmp(Call& c) {
    gaddr buf = c.ptr(); std::uint32_t val = c.u32();
    if (r32(buf) != kJmpMagic) fatal("longjmp to a jmp_buf that setjmp never filled (%08x)", buf);
    auto& ext = c.jit.ExtRegs();
    for (int i = 4; i <= 11; i++) c.r[i] = r32(buf + 4 * (i - 3));
    c.r[13] = r32(buf + 36);
    c.r[14] = r32(buf + 40);  // the stub's "bx lr" then returns from setjmp a second time
    for (int i = 0; i < 16; i++) ext[16 + i] = r32(buf + 44 + 4 * i);
    c.ret(val ? val : 1);
}

// ---- dynamic loading: the game may look up functions by name; we hand out our own stubs ----
thread_local gaddr t_dlerror = 0;
void h_dlopen(Call& c) {
    const char* name = c.str();
    log(Level::Debug, "game dlopen(%s)", name ? name : "NULL");
    c.ret(0x0D10);  // any non-null handle; every lookup goes to the host imports
}
void h_dlsym(Call& c) {
    c.ptr();
    const char* name = c.str();
    if (name && has_import(name)) { c.ret(import_function(name)); return; }
    log(Level::Warn, "game dlsym(%s): not provided", name ? name : "NULL");
    t_dlerror = thread_string(2, "symbol not found");
    c.ret(0);
}
void h_dlclose(Call& c) { c.ret(0); }
void h_dlerror(Call& c) { gaddr e = t_dlerror; t_dlerror = 0; c.ret(e); }

void h_lrand48(Call& c) { c.ret(static_cast<std::uint32_t>(::lrand48())); }
void h_srand48(Call& c) { ::srand48(c.i32()); }

Registrar reg({
    {"malloc", h_malloc}, {"free", h_free}, {"calloc", h_calloc}, {"realloc", h_realloc},
    {"memcpy", wrap<&std::memcpy>}, {"memmove", wrap<&std::memmove>}, {"memset", wrap<&std::memset>},
    {"memcmp", wrap<&std::memcmp>}, {"memchr", h_memchr}, {"memrchr", h_memrchr}, {"memmem", h_memmem},
    {"strlen", wrap<&std::strlen>}, {"strnlen", wrap<&::strnlen>}, {"strcmp", wrap<&std::strcmp>},
    {"strncmp", wrap<&std::strncmp>}, {"strcasecmp", wrap<&::strcasecmp>}, {"strncasecmp", wrap<&::strncasecmp>},
    {"strcpy", wrap<&std::strcpy>}, {"strncpy", wrap<&std::strncpy>}, {"strcat", wrap<&std::strcat>},
    {"strncat", wrap<&std::strncat>}, {"strlcat", wrap<&::strlcat>}, {"strcoll", wrap<&std::strcoll>},
    {"strxfrm", wrap<&std::strxfrm>}, {"strchr", h_strchr}, {"strrchr", h_strrchr}, {"strstr", h_strstr},
    {"strpbrk", h_strpbrk}, {"strdup", h_strdup}, {"strtok_r", h_strtok_r}, {"strerror", h_strerror},
    {"strerror_r", h_strerror_r}, {"basename", h_basename},
    {"strtol", h_strtol}, {"strtoul", h_strtoul}, {"strtoll", h_strtoll}, {"strtod", h_strtod},
    {"atoi", h_atoi}, {"atoll", h_atoll},
    {"qsort", h_qsort}, {"bsearch", h_bsearch}, {"getenv", h_getenv}, {"lrand48", h_lrand48}, {"srand48", h_srand48},
    {"exit", h_exit}, {"abort", h_abort}, {"__stack_chk_fail", h_stack_chk_fail}, {"__assert2", h_assert2},
    {"__cxa_atexit", h_cxa_atexit}, {"__cxa_finalize", h_cxa_finalize}, {"__errno", h_errno},
    {"__gnu_Unwind_Find_exidx", h_unwind_find_exidx},
    {"setjmp", h_setjmp}, {"sigsetjmp", h_sigsetjmp}, {"longjmp", h_longjmp}, {"siglongjmp", h_longjmp},
    {"dlopen", h_dlopen}, {"dlsym", h_dlsym}, {"dlclose", h_dlclose}, {"dlerror", h_dlerror},
}, {
    {"__stack_chk_guard", make_stack_guard}, {"__sF", make_sF}, {"_ctype_", make_ctype},
    {"_tolower_tab_", [] { return make_case_table(true); }}, {"_toupper_tab_", [] { return make_case_table(false); }},
    {"optarg", make_word}, {"optind", make_optind},
});

}  // namespace

void set_unwind_table(gaddr lib_start, gaddr lib_end, gaddr exidx, std::uint32_t count) {
    g_lib_start = lib_start;
    g_lib_end = lib_end;
    g_exidx = exidx;
    g_exidx_count = count;
}

gaddr thread_string(int slot, const char* s) {
    constexpr int kSlots = 8;
    constexpr std::size_t kSize = 512;
    thread_local gaddr bufs[kSlots] = {};
    if (!bufs[slot]) bufs[slot] = galloc(kSize);
    std::snprintf(gp<char>(bufs[slot]), kSize, "%s", s ? s : "");
    return bufs[slot];
}

}  // namespace phx
