// stdio: guest FILE* values are handles (stdin/out/err point into __sF); each maps to a host FILE*.
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <mutex>
#include <string>
#include <unordered_map>

#include "../imports.h"
#include "../log.h"
#include "format.h"
#include "hle.h"

namespace phx {

namespace {

std::mutex mu;
std::unordered_map<gaddr, FILE*> files;
bool std_registered = false;

void register_std_locked() {
    if (std_registered) return;
    std_registered = true;
    gaddr sf = import_data("__sF");
    files[sf] = stdin;
    files[sf + 84] = stdout;
    files[sf + 168] = stderr;
}

FILE* F(Call& c) { return host_file(c.ptr()); }

void h_fopen(Call& c) {
    const char* path = c.str(); const char* mode = c.str();
    FILE* f = std::fopen(path, mode);
    c.ret(f ? guest_file(f) : 0);
}
void h_fdopen(Call& c) {
    int fd = c.i32(); const char* mode = c.str();
    FILE* f = ::fdopen(fd, mode);
    c.ret(f ? guest_file(f) : 0);
}
void h_freopen(Call& c) {
    const char* path = c.str(); const char* mode = c.str(); gaddr g = c.ptr();
    FILE* f = std::freopen(path, mode, host_file(g));
    std::lock_guard<std::mutex> lock(mu);
    if (f) files[g] = f; else files.erase(g);
    c.ret(f ? g : 0);
}
void h_fclose(Call& c) {
    gaddr g = c.ptr();
    FILE* f = host_file(g);
    {
        std::lock_guard<std::mutex> lock(mu);
        files.erase(g);
    }
    c.ret(f ? static_cast<std::uint32_t>(std::fclose(f)) : static_cast<std::uint32_t>(EOF));
}
void h_fflush(Call& c) { gaddr g = c.ptr(); c.ret(static_cast<std::uint32_t>(std::fflush(g ? host_file(g) : nullptr))); }
void h_fgets(Call& c) {
    gaddr buf = c.ptr(); int n = c.i32(); FILE* f = F(c);
    c.ret(std::fgets(gp<char>(buf), n, f) ? buf : 0);
}
void h_fputs(Call& c) { const char* s = c.str(); c.ret(static_cast<std::uint32_t>(std::fputs(s, F(c)))); }
void h_fputc(Call& c) { int ch = c.i32(); c.ret(static_cast<std::uint32_t>(std::fputc(ch, F(c)))); }
void h_fread(Call& c) {
    void* p = c.p<void>(); std::uint32_t size = c.u32(), n = c.u32();
    c.ret(static_cast<std::uint32_t>(std::fread(p, size, n, F(c))));
}
void h_fwrite(Call& c) {
    const void* p = c.p<const void>(); std::uint32_t size = c.u32(), n = c.u32();
    c.ret(static_cast<std::uint32_t>(std::fwrite(p, size, n, F(c))));
}
void h_fseek(Call& c) { FILE* f = F(c); long off = c.i32(); int whence = c.i32(); c.ret(static_cast<std::uint32_t>(std::fseek(f, off, whence))); }
void h_ftell(Call& c) { long v = std::ftell(F(c)); c.ret(static_cast<std::uint32_t>(v > INT32_MAX ? -1 : v)); }
void h_getc(Call& c) { c.ret(static_cast<std::uint32_t>(std::getc(F(c)))); }
void h_putc(Call& c) { int ch = c.i32(); c.ret(static_cast<std::uint32_t>(std::putc(ch, F(c)))); }
void h_ungetc(Call& c) { int ch = c.i32(); c.ret(static_cast<std::uint32_t>(std::ungetc(ch, F(c)))); }
void h_setvbuf(Call& c) {
    FILE* f = F(c); c.ptr(); int mode = c.i32(); std::uint32_t size = c.u32();
    // The guest buffer would outlive nothing we control; let the host pick its own buffer.
    c.ret(static_cast<std::uint32_t>(std::setvbuf(f, nullptr, mode, size)));
}
void h_getwc(Call& c) { c.ret(static_cast<std::uint32_t>(std::getwc(F(c)))); }
void h_putwc(Call& c) { wchar_t ch = static_cast<wchar_t>(c.u32()); c.ret(static_cast<std::uint32_t>(std::putwc(ch, F(c)))); }
void h_ungetwc(Call& c) { wint_t ch = c.u32(); c.ret(static_cast<std::uint32_t>(std::ungetwc(ch, F(c)))); }
void h_puts(Call& c) { c.ret(static_cast<std::uint32_t>(std::puts(c.str()))); }
void h_perror(Call& c) {
    const char* s = c.str();
    log(Level::Warn, "game perror: %s%s%s", s ? s : "", s ? ": " : "", std::strerror(errno));
}
void h_remove(Call& c) { c.ret(static_cast<std::uint32_t>(std::remove(c.str()))); }

// ---- formatted output ----
void h_printf(Call& c) { const char* fmt = c.str(); std::string s = gformat(fmt, c); std::fputs(s.c_str(), stdout); c.ret(static_cast<std::uint32_t>(s.size())); }
void h_vprintf(Call& c) { const char* fmt = c.str(); VaList va{c.ptr()}; std::string s = gformat(fmt, va); std::fputs(s.c_str(), stdout); c.ret(static_cast<std::uint32_t>(s.size())); }
void h_fprintf(Call& c) { FILE* f = F(c); const char* fmt = c.str(); std::string s = gformat(fmt, c); std::fputs(s.c_str(), f); c.ret(static_cast<std::uint32_t>(s.size())); }
void h_vfprintf(Call& c) { FILE* f = F(c); const char* fmt = c.str(); VaList va{c.ptr()}; std::string s = gformat(fmt, va); std::fputs(s.c_str(), f); c.ret(static_cast<std::uint32_t>(s.size())); }

void to_buffer(Call& c, gaddr buf, std::uint32_t size, const std::string& s) {
    if (size) {
        std::size_t n = s.size() < size ? s.size() : size - 1;
        std::memcpy(g2h(buf), s.data(), n);
        gp<char>(buf)[n] = '\0';
    }
    c.ret(static_cast<std::uint32_t>(s.size()));
}
void h_sprintf(Call& c) { gaddr buf = c.ptr(); const char* fmt = c.str(); std::string s = gformat(fmt, c); to_buffer(c, buf, 0xFFFFFFFF, s); }
void h_vsprintf(Call& c) { gaddr buf = c.ptr(); const char* fmt = c.str(); VaList va{c.ptr()}; std::string s = gformat(fmt, va); to_buffer(c, buf, 0xFFFFFFFF, s); }
void h_snprintf(Call& c) { gaddr buf = c.ptr(); std::uint32_t n = c.u32(); const char* fmt = c.str(); std::string s = gformat(fmt, c); to_buffer(c, buf, n, s); }
void h_vsnprintf(Call& c) { gaddr buf = c.ptr(); std::uint32_t n = c.u32(); const char* fmt = c.str(); VaList va{c.ptr()}; std::string s = gformat(fmt, va); to_buffer(c, buf, n, s); }

void h_sscanf(Call& c) { const char* in = c.str(); const char* fmt = c.str(); c.ret(static_cast<std::uint32_t>(gscanf(in, fmt, c))); }

Registrar reg({
    {"fopen", h_fopen}, {"fdopen", h_fdopen}, {"freopen", h_freopen}, {"fclose", h_fclose}, {"fflush", h_fflush},
    {"fgets", h_fgets}, {"fputs", h_fputs}, {"fputc", h_fputc}, {"fread", h_fread}, {"fwrite", h_fwrite},
    {"fseek", h_fseek}, {"ftell", h_ftell}, {"getc", h_getc}, {"putc", h_putc}, {"ungetc", h_ungetc},
    {"setvbuf", h_setvbuf}, {"getwc", h_getwc}, {"putwc", h_putwc}, {"ungetwc", h_ungetwc}, {"puts", h_puts},
    {"perror", h_perror}, {"remove", h_remove},
    {"printf", h_printf}, {"vprintf", h_vprintf}, {"fprintf", h_fprintf}, {"vfprintf", h_vfprintf},
    {"sprintf", h_sprintf}, {"vsprintf", h_vsprintf}, {"snprintf", h_snprintf}, {"vsnprintf", h_vsnprintf},
    {"sscanf", h_sscanf},
});

}  // namespace

FILE* host_file(gaddr g) {
    std::lock_guard<std::mutex> lock(mu);
    register_std_locked();
    auto it = files.find(g);
    if (it == files.end()) fatal("unknown FILE* %08x", g);
    return it->second;
}

gaddr guest_file(FILE* f) {
    gaddr g = galloc(84);
    std::memset(g2h(g), 0, 84);
    std::lock_guard<std::mutex> lock(mu);
    register_std_locked();
    files[g] = f;
    return g;
}

}  // namespace phx
