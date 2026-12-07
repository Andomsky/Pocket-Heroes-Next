// Logging for the translator itself: logcat on Android, stderr elsewhere.
#pragma once

#include <cstdarg>

namespace phx {

enum class Level { Debug = 3, Info = 4, Warn = 5, Error = 6 };

void vlog(Level level, const char* tag, const char* fmt, std::va_list ap);
void log(Level level, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
[[noreturn]] void fatal(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// Writes an already formatted line under the given tag (used for the game's own log output).
void log_line(Level level, const char* tag, const char* text);

}  // namespace phx

#define PHX_LOGD(...) ::phx::log(::phx::Level::Debug, __VA_ARGS__)
#define PHX_LOGI(...) ::phx::log(::phx::Level::Info, __VA_ARGS__)
#define PHX_LOGW(...) ::phx::log(::phx::Level::Warn, __VA_ARGS__)
