// Wide characters and locale. The game runs in the "C" locale; wchar_t is 32-bit on both sides.
#include <clocale>
#include <cstring>
#include <cwchar>
#include <cwctype>

#include "../imports.h"
#include "hle.h"

namespace phx {

namespace {

void h_setlocale(Call& c) { c.i32(); c.str(); c.ret(thread_string(3, "C")); }

// Multibyte conversion in the C locale: one byte is one character.
void h_mbrtowc(Call& c) {
    wchar_t* out = c.p<wchar_t>(); const char* s = c.str(); std::uint32_t n = c.u32();
    if (!s) { c.ret(0); return; }
    if (!n) { c.ret(static_cast<std::uint32_t>(-2)); return; }
    unsigned char ch = static_cast<unsigned char>(*s);
    if (out) *out = ch;
    c.ret(ch ? 1 : 0);
}
void h_wcrtomb(Call& c) {
    char* out = c.p<char>(); std::uint32_t wc = c.u32();
    if (!out) { c.ret(1); return; }
    if (wc > 0xFF) { errno = EILSEQ; c.ret(static_cast<std::uint32_t>(-1)); return; }
    *out = static_cast<char>(wc);
    c.ret(1);
}
void h_btowc(Call& c) { int ch = c.i32(); c.ret(ch == EOF ? static_cast<std::uint32_t>(WEOF) : static_cast<unsigned char>(ch)); }
void h_wctob(Call& c) { std::uint32_t wc = c.u32(); c.ret(wc <= 0xFF ? wc : static_cast<std::uint32_t>(EOF)); }

// wctype() hands out small numbers; iswctype() maps them back.
const char* const kClasses[] = {"alnum", "alpha", "blank", "cntrl", "digit", "graph",
                                "lower", "print", "punct", "space", "upper", "xdigit"};
void h_wctype(Call& c) {
    const char* name = c.str();
    for (std::uint32_t i = 0; i < 12; i++) if (name && !std::strcmp(name, kClasses[i])) { c.ret(i + 1); return; }
    c.ret(0);
}
void h_iswctype(Call& c) {
    wint_t ch = c.u32(); std::uint32_t t = c.u32();
    c.ret(t >= 1 && t <= 12 ? (std::iswctype(ch, std::wctype(kClasses[t - 1])) ? 1 : 0) : 0);
}
wint_t x_towlower(wint_t c) { return std::towlower(c); }
wint_t x_towupper(wint_t c) { return std::towupper(c); }

void h_wmemchr(Call& c) {
    const wchar_t* s = c.p<const wchar_t>(); wchar_t ch = static_cast<wchar_t>(c.u32()); std::uint32_t n = c.u32();
    const wchar_t* r = n ? std::wmemchr(s, ch, n) : nullptr;
    c.ret(r ? h2g(r) : 0);
}

Registrar reg({
    {"setlocale", h_setlocale}, {"mbrtowc", h_mbrtowc}, {"wcrtomb", h_wcrtomb}, {"btowc", h_btowc},
    {"wctob", h_wctob}, {"wctype", h_wctype}, {"iswctype", h_iswctype}, {"towlower", wrap<&x_towlower>},
    {"towupper", wrap<&x_towupper>}, {"wcslen", wrap<&std::wcslen>}, {"wcscoll", wrap<&std::wcscoll>},
    {"wcsxfrm", wrap<&std::wcsxfrm>}, {"wmemchr", h_wmemchr}, {"wmemcmp", wrap<&std::wmemcmp>},
    {"wmemcpy", wrap<&std::wmemcpy>}, {"wmemmove", wrap<&std::wmemmove>}, {"wmemset", wrap<&std::wmemset>},
});

}  // namespace
}  // namespace phx
