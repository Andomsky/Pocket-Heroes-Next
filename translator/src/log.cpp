#include "log.h"

#include <cstdio>
#include <cstdlib>

#ifdef __ANDROID__
#include <android/log.h>
#endif

namespace phx {

static constexpr const char* kTag = "PocketHeroesNext";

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
    std::va_list ap;
    va_start(ap, fmt);
    vlog(Level::Error, kTag, fmt, ap);
    va_end(ap);
    std::abort();
}

}  // namespace phx
