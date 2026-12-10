#include "log.h"

#include <cstdio>
#include <cstdlib>

#ifdef __ANDROID__
#include <android/log.h>
#endif

namespace phx {

static constexpr const char* kTag = "PocketHeroesNext";
static char g_last_words[512];
static void (*g_fatal_context)(char*, unsigned) = nullptr;

void set_last_words_file(const char* path) { std::snprintf(g_last_words, sizeof g_last_words, "%s", path); }
void set_fatal_context(void (*describe)(char*, unsigned)) { g_fatal_context = describe; }

#ifndef PHX_BUILD_ID
#define PHX_BUILD_ID "dev"
#endif

void last_words(const char* text) {
    if (!g_last_words[0]) return;
    if (FILE* f = std::fopen(g_last_words, "a")) {
        std::fprintf(f, "[translator %s]\n%s\n", PHX_BUILD_ID, text);
        std::fclose(f);
    }
}

void log_line(Level level, const char* tag, const char* text) {
#ifdef __ANDROID__
    __android_log_write(static_cast<int>(level), tag, text);
#else
    static const char letters[] = "??VDIWEF";
    std::fprintf(stderr, "%c/%s: %s\n", letters[static_cast<int>(level) & 7], tag, text);
#endif
}

void vlog(Level level, const char* tag, const char* fmt, std::va_list ap) {
    char buf[2048];
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    log_line(level, tag, buf);
}

void log(Level level, const char* fmt, ...) {
    std::va_list ap;
    va_start(ap, fmt);
    vlog(level, kTag, fmt, ap);
    va_end(ap);
}

void fatal(const char* fmt, ...) {
    static char buf[8192];  // fatal ends the process; no allocation on this path
    std::va_list ap;
    va_start(ap, fmt);
    int n = std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0) n = 0;
    if (g_fatal_context && static_cast<unsigned>(n) + 2 < sizeof buf) {
        buf[n] = '\n';
        g_fatal_context(buf + n + 1, sizeof buf - n - 1);
    }
    log_line(Level::Error, kTag, buf);
    last_words(buf);
    std::abort();
}

}  // namespace phx
