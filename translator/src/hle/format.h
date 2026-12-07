// printf and scanf with guest arguments. The guest is ILP32: long, size_t and pointers are 32-bit, long
// double is a double; each conversion is handed to the host formatter with a host-sized type.
#pragma once

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../memory.h"

namespace phx {

namespace detail {
template <class T>
void append(std::string& out, const std::string& spec, T value) {
    char small[256];
    int n = std::snprintf(small, sizeof small, spec.c_str(), value);
    if (n < 0) return;
    if (static_cast<std::size_t>(n) < sizeof small) {
        out.append(small, static_cast<std::size_t>(n));
        return;
    }
    std::vector<char> big(static_cast<std::size_t>(n) + 1);
    std::snprintf(big.data(), big.size(), spec.c_str(), value);
    out.append(big.data(), static_cast<std::size_t>(n));
}
}  // namespace detail

// Src has u32() and u64() reading the next guest argument (Call or VaList).
template <class Src>
std::string gformat(const char* fmt, Src& a) {
    std::string out;
    if (!fmt) return "(null)";
    for (const char* p = fmt; *p;) {
        if (*p != '%') {
            out += *p++;
            continue;
        }
        const char* start = p++;
        if (*p == '%') {
            out += '%';
            p++;
            continue;
        }
        std::string spec = "%";
        while (*p && std::strchr("-+ #0'", *p)) spec += *p++;
        if (*p == '*') {
            spec += std::to_string(static_cast<std::int32_t>(a.u32()));
            p++;
        } else {
            while (std::isdigit(static_cast<unsigned char>(*p))) spec += *p++;
        }
        if (*p == '.') {
            spec += *p++;
            if (*p == '*') {
                spec += std::to_string(static_cast<std::int32_t>(a.u32()));
                p++;
            } else {
                while (std::isdigit(static_cast<unsigned char>(*p))) spec += *p++;
            }
        }
        enum { None, HH, H, L, LL, Z } len = None;
        if (*p == 'h') { p++; if (*p == 'h') { p++; len = HH; } else len = H; }
        else if (*p == 'l') { p++; if (*p == 'l') { p++; len = LL; } else len = L; }
        else if (*p == 'q' || *p == 'j') { p++; len = LL; }
        else if (*p == 'z' || *p == 't') { p++; len = Z; }
        else if (*p == 'L') { p++; }  // long double is double on ARM EABI
        char conv = *p ? *p++ : '\0';
        switch (conv) {
        case 'd': case 'i': {
            long long v = len == LL ? static_cast<long long>(a.u64()) : static_cast<std::int32_t>(a.u32());
            if (len == HH) v = static_cast<signed char>(v);
            if (len == H) v = static_cast<short>(v);
            detail::append(out, spec + "ll" + conv, v);
            break;
        }
        case 'u': case 'o': case 'x': case 'X': {
            unsigned long long v = len == LL ? a.u64() : a.u32();
            if (len == HH) v = static_cast<unsigned char>(v);
            if (len == H) v = static_cast<unsigned short>(v);
            detail::append(out, spec + "ll" + conv, v);
            break;
        }
        case 'c':
            if (len == L) detail::append(out, spec + "lc", static_cast<wint_t>(a.u32()));
            else detail::append(out, spec + "c", static_cast<int>(a.u32()));
            break;
        case 's': {
            gaddr s = a.u32();
            if (len == L) {
                if (s) detail::append(out, spec + "ls", gp<const wchar_t>(s));
                else detail::append(out, spec + "s", "(null)");
            } else {
                detail::append(out, spec + "s", s ? gstr(s) : "(null)");
            }
            break;
        }
        case 'p':
            detail::append(out, std::string("%#") + "x", a.u32());
            break;
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A': {
            std::uint64_t bits = a.u64();
            double d;
            std::memcpy(&d, &bits, 8);
            detail::append(out, spec + conv, d);
            break;
        }
        case 'n': {
            gaddr dst = a.u32();
            if (dst) {
                if (len == LL) { std::uint64_t v = out.size(); std::memcpy(g2h(dst), &v, 8); }
                else if (len == H) { std::uint16_t v = static_cast<std::uint16_t>(out.size()); std::memcpy(g2h(dst), &v, 2); }
                else if (len == HH) { *gp<std::uint8_t>(dst) = static_cast<std::uint8_t>(out.size()); }
                else w32(dst, static_cast<std::uint32_t>(out.size()));
            }
            break;
        }
        default:
            out.append(start, p);  // unknown conversion: keep it as written
            break;
        }
    }
    return out;
}

// sscanf: rewrites the guest format for host sizes and passes the guest's result pointers through.
template <class Src>
int gscanf(const char* input, const char* fmt, Src& a) {
    std::string hostfmt;
    std::vector<void*> ptrs;
    for (const char* p = fmt; *p;) {
        if (*p != '%') { hostfmt += *p++; continue; }
        hostfmt += *p++;
        if (*p == '%') { hostfmt += *p++; continue; }
        bool suppress = false;
        if (*p == '*') { suppress = true; hostfmt += *p++; }
        while (std::isdigit(static_cast<unsigned char>(*p))) hostfmt += *p++;
        std::string len;
        if (*p == 'h') { len += *p++; if (*p == 'h') len += *p++; }
        else if (*p == 'l') { p++; if (*p == 'l') { p++; len = "ll"; } else len = "l"; }
        else if (*p == 'q' || *p == 'j') { p++; len = "ll"; }
        else if (*p == 'z' || *p == 't') { p++; }
        else if (*p == 'L') { p++; len = "l"; }  // long double is a double
        char conv = *p;
        if (!conv) break;
        p++;
        if (std::strchr("diouxXn", conv)) {
            if (len == "l") len.clear();  // guest long is 32-bit
            hostfmt += len;
            hostfmt += conv;
        } else if (conv == 'p') {
            hostfmt += 'x';  // guest pointers are 32-bit
        } else if (conv == '[') {
            hostfmt += len;
            hostfmt += '[';
            if (*p == '^') hostfmt += *p++;
            if (*p == ']') hostfmt += *p++;
            while (*p && *p != ']') hostfmt += *p++;
            if (*p) hostfmt += *p++;
        } else {
            hostfmt += len;
            hostfmt += conv;
        }
        if (!suppress) {
            gaddr dst = a.u32();
            ptrs.push_back(dst ? g2h(dst) : nullptr);
        }
    }
    if (ptrs.size() > 24) return -1;
    ptrs.resize(24, nullptr);
    return std::sscanf(input, hostfmt.c_str(), ptrs[0], ptrs[1], ptrs[2], ptrs[3], ptrs[4], ptrs[5], ptrs[6],
                       ptrs[7], ptrs[8], ptrs[9], ptrs[10], ptrs[11], ptrs[12], ptrs[13], ptrs[14], ptrs[15],
                       ptrs[16], ptrs[17], ptrs[18], ptrs[19], ptrs[20], ptrs[21], ptrs[22], ptrs[23]);
}

}  // namespace phx
