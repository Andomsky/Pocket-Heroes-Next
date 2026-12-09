// POSIX: file descriptors, directories, stat, mmap, time, signals, processes, sockets, syslog.
// Structures whose layout differs between 32-bit bionic and the host are converted field by field.
#include <dirent.h>
#include <fcntl.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "../imports.h"
#include "../log.h"
#include "format.h"
#include "hle.h"

namespace phx {

namespace {

std::uint32_t res(long v) { return static_cast<std::uint32_t>(v); }

// ---- open flags: ARM numbering differs from x86-64 for a few bits ----
int host_open_flags(std::uint32_t g) {
    constexpr std::uint32_t kArmDirectory = 040000, kArmNoFollow = 0100000, kArmDirect = 0200000, kArmLargeFile = 0400000;
    int h = static_cast<int>(g & ~(kArmDirectory | kArmNoFollow | kArmDirect | kArmLargeFile));
    if (g & kArmDirectory) h |= O_DIRECTORY;
    if (g & kArmNoFollow) h |= O_NOFOLLOW;
    if (g & kArmDirect) h |= O_DIRECT;
    return h;
}
std::uint32_t guest_open_flags(int h) {
    std::uint32_t g = static_cast<std::uint32_t>(h & ~(O_DIRECTORY | O_NOFOLLOW | O_DIRECT));
#ifdef O_LARGEFILE
    g &= ~static_cast<std::uint32_t>(O_LARGEFILE);
#endif
    if (h & O_DIRECTORY) g |= 040000;
    if (h & O_NOFOLLOW) g |= 0100000;
    if (h & O_DIRECT) g |= 0200000;
    return g;
}

void h_open(Call& c) {
    const char* path = c.str(); std::uint32_t flags = c.u32(); std::uint32_t mode = c.u32();
    c.ret(res(::open(path, host_open_flags(flags), mode)));
}
void h_fcntl(Call& c) {
    int fd = c.i32(), cmd = c.i32(); std::uint32_t arg = c.u32();
    switch (cmd) {
    case F_GETFL: { int r = ::fcntl(fd, F_GETFL); c.ret(r < 0 ? res(r) : guest_open_flags(r)); return; }
    case F_SETFL: c.ret(res(::fcntl(fd, F_SETFL, host_open_flags(arg)))); return;
    case F_GETFD: case F_SETFD: case F_DUPFD: c.ret(res(::fcntl(fd, cmd, static_cast<int>(arg)))); return;
    default: errno = EINVAL; c.ret(res(-1)); return;
    }
}
void h_ioctl(Call& c) {
    int fd = c.i32(); std::uint32_t req = c.u32(); gaddr arg = c.ptr();
    if (req == FIONBIO || req == FIONREAD) { c.ret(res(::ioctl(fd, req, g2h(arg)))); return; }
    errno = ENOTTY;
    c.ret(res(-1));
}
void h_lseek(Call& c) { int fd = c.i32(); std::int32_t off = c.i32(); int wh = c.i32(); off_t r = ::lseek(fd, off, wh); c.ret(r > INT32_MAX ? res(-1) : res(r)); }
void h_writev(Call& c) {
    int fd = c.i32(); gaddr iov = c.ptr(); int n = c.i32();
    std::vector<iovec> v(n > 0 ? n : 0);
    for (int i = 0; i < n; i++) v[i] = {g2h(r32(iov + 8 * i)), r32(iov + 8 * i + 4)};
    c.ret(res(::writev(fd, v.data(), n)));
}

// ---- stat: bionic's 32-bit ARM struct stat (104 bytes) ----
void put_stat(gaddr g, const struct stat& s) {
    std::memset(g2h(g), 0, 104);
    auto w64 = [&](std::uint32_t off, std::uint64_t v) { std::memcpy(g2h(g + off), &v, 8); };
    w64(0, s.st_dev);
    w32(g + 12, static_cast<std::uint32_t>(s.st_ino));
    w32(g + 16, s.st_mode);
    w32(g + 20, static_cast<std::uint32_t>(s.st_nlink));
    w32(g + 24, s.st_uid);
    w32(g + 28, s.st_gid);
    w64(32, s.st_rdev);
    w64(48, static_cast<std::uint64_t>(s.st_size));
    w32(g + 56, static_cast<std::uint32_t>(s.st_blksize));
    w64(64, static_cast<std::uint64_t>(s.st_blocks));
    w32(g + 72, static_cast<std::uint32_t>(s.st_atim.tv_sec)); w32(g + 76, static_cast<std::uint32_t>(s.st_atim.tv_nsec));
    w32(g + 80, static_cast<std::uint32_t>(s.st_mtim.tv_sec)); w32(g + 84, static_cast<std::uint32_t>(s.st_mtim.tv_nsec));
    w32(g + 88, static_cast<std::uint32_t>(s.st_ctim.tv_sec)); w32(g + 92, static_cast<std::uint32_t>(s.st_ctim.tv_nsec));
    w64(96, s.st_ino);
}
void h_stat(Call& c) {
    const char* path = c.str(); gaddr out = c.ptr();
    struct stat s;
    int r = ::stat(path, &s);
    if (r == 0) put_stat(out, s);
    c.ret(res(r));
}
void h_fstat(Call& c) {
    int fd = c.i32(); gaddr out = c.ptr();
    struct stat s;
    int r = ::fstat(fd, &s);
    if (r == 0) put_stat(out, s);
    c.ret(res(r));
}

// ---- directories: struct dirent has the same layout in 32-bit bionic and on 64-bit hosts ----
std::mutex dir_mu;
std::unordered_map<gaddr, DIR*> dirs;
void h_opendir(Call& c) {
    DIR* d = ::opendir(c.str());
    if (!d) { c.ret(0); return; }
    gaddr g = galloc(sizeof(dirent));  // handle doubles as the readdir() buffer
    std::lock_guard<std::mutex> lock(dir_mu);
    dirs[g] = d;
    c.ret(g);
}
DIR* find_dir(gaddr g) {
    std::lock_guard<std::mutex> lock(dir_mu);
    auto it = dirs.find(g);
    if (it == dirs.end()) fatal("unknown DIR* %08x", g);
    return it->second;
}
void h_readdir(Call& c) {
    gaddr g = c.ptr();
    dirent* e = ::readdir(find_dir(g));
    if (!e) { c.ret(0); return; }
    static_assert(sizeof(dirent) == 280, "dirent layout");
    std::memcpy(g2h(g), e, sizeof(dirent));
    c.ret(g);
}
void h_closedir(Call& c) {
    gaddr g = c.ptr();
    DIR* d = find_dir(g);
    {
        std::lock_guard<std::mutex> lock(dir_mu);
        dirs.erase(g);
    }
    gfree(g);
    c.ret(res(::closedir(d)));
}

// ---- mmap: anonymous or private file mappings, copied into guest pages ----
std::mutex map_mu;
std::map<gaddr, std::uint32_t> maps;
void h_mmap(Call& c) {
    c.ptr(); std::uint32_t len = c.u32(); c.i32(); std::uint32_t flags = c.u32(); int fd = c.i32(); std::uint32_t off = c.u32();
    if (!len) { errno = EINVAL; c.ret(0xFFFFFFFF); return; }
    if ((flags & MAP_SHARED) && fd >= 0) log(Level::Warn, "game mmap(MAP_SHARED) of fd %d: changes will not reach the file", fd);
    gaddr a = gpages(len);
    if (fd >= 0) {
        std::uint32_t done = 0;
        while (done < len) {
            ssize_t n = ::pread(fd, g2h(a + done), len - done, static_cast<off_t>(off) + done);
            if (n <= 0) break;
            done += static_cast<std::uint32_t>(n);
        }
    }
    std::lock_guard<std::mutex> lock(map_mu);
    maps[a] = len;
    c.ret(a);
}
void h_munmap(Call& c) {
    gaddr a = c.ptr(); std::uint32_t len = c.u32();
    std::lock_guard<std::mutex> lock(map_mu);
    auto it = maps.find(a);
    if (it == maps.end()) { errno = EINVAL; c.ret(res(-1)); return; }
    if (len != it->second) log(Level::Warn, "game munmap of %u bytes, mapped %u", len, it->second);
    gpages_free(a, it->second);
    maps.erase(it);
    c.ret(0);
}

// ---- time ----
void h_time(Call& c) { gaddr out = c.ptr(); std::time_t t = std::time(nullptr); if (out) w32(out, static_cast<std::uint32_t>(t)); c.ret(static_cast<std::uint32_t>(t)); }
void h_gettimeofday(Call& c) {
    gaddr tv = c.ptr(); gaddr tz = c.ptr();
    timeval t;
    int r = ::gettimeofday(&t, nullptr);
    if (tv) { w32(tv, static_cast<std::uint32_t>(t.tv_sec)); w32(tv + 4, static_cast<std::uint32_t>(t.tv_usec)); }
    if (tz) { w32(tz, 0); w32(tz + 4, 0); }
    c.ret(res(r));
}
void h_clock_gettime(Call& c) {
    int id = c.i32(); gaddr ts = c.ptr();
    timespec t;
    int r = ::clock_gettime(id, &t);
    if (r == 0) { w32(ts, static_cast<std::uint32_t>(t.tv_sec)); w32(ts + 4, static_cast<std::uint32_t>(t.tv_nsec)); }
    c.ret(res(r));
}
// bionic struct tm (32-bit): nine ints, long tm_gmtoff, const char* tm_zone = 44 bytes.
void put_tm(gaddr g, const std::tm& t) {
    const int f[9] = {t.tm_sec, t.tm_min, t.tm_hour, t.tm_mday, t.tm_mon, t.tm_year, t.tm_wday, t.tm_yday, t.tm_isdst};
    for (int i = 0; i < 9; i++) w32(g + 4 * i, static_cast<std::uint32_t>(f[i]));
    w32(g + 36, static_cast<std::uint32_t>(t.tm_gmtoff));
    w32(g + 40, 0);
}
std::tm get_tm(gaddr g) {
    std::tm t{};
    int* f[9] = {&t.tm_sec, &t.tm_min, &t.tm_hour, &t.tm_mday, &t.tm_mon, &t.tm_year, &t.tm_wday, &t.tm_yday, &t.tm_isdst};
    for (int i = 0; i < 9; i++) *f[i] = static_cast<int>(r32(g + 4 * i));
    t.tm_gmtoff = static_cast<std::int32_t>(r32(g + 36));
    return t;
}
gaddr thread_tm() {
    thread_local gaddr tm = 0;
    if (!tm) tm = gcalloc(1, 44);
    return tm;
}
void h_localtime(Call& c) { std::time_t t = static_cast<std::int32_t>(r32(c.ptr())); std::tm out; ::localtime_r(&t, &out); put_tm(thread_tm(), out); c.ret(thread_tm()); }
void h_gmtime(Call& c) { std::time_t t = static_cast<std::int32_t>(r32(c.ptr())); std::tm out; ::gmtime_r(&t, &out); put_tm(thread_tm(), out); c.ret(thread_tm()); }
void h_gmtime_r(Call& c) { std::time_t t = static_cast<std::int32_t>(r32(c.ptr())); gaddr res_tm = c.ptr(); std::tm out; ::gmtime_r(&t, &out); put_tm(res_tm, out); c.ret(res_tm); }
void h_strftime(Call& c) {
    char* buf = c.p<char>(); std::uint32_t max = c.u32(); const char* fmt = c.str(); std::tm t = get_tm(c.ptr());
    c.ret(static_cast<std::uint32_t>(std::strftime(buf, max, fmt, &t)));
}
void h_wcsftime(Call& c) {
    wchar_t* buf = c.p<wchar_t>(); std::uint32_t max = c.u32(); const wchar_t* fmt = c.p<const wchar_t>(); std::tm t = get_tm(c.ptr());
    c.ret(static_cast<std::uint32_t>(std::wcsftime(buf, max, fmt, &t)));
}
void h_usleep(Call& c) { c.ret(res(::usleep(c.u32()))); }

// ---- select / poll ----
void h_select(Call& c) {
    int n = c.i32(); fd_set* r = c.p<fd_set>(); fd_set* w = c.p<fd_set>(); fd_set* e = c.p<fd_set>(); gaddr tv = c.ptr();
    timeval t, *tp = nullptr;
    if (tv) { t.tv_sec = static_cast<std::int32_t>(r32(tv)); t.tv_usec = static_cast<std::int32_t>(r32(tv + 4)); tp = &t; }
    int ret = ::select(n, r, w, e, tp);
    if (tv) { w32(tv, static_cast<std::uint32_t>(t.tv_sec)); w32(tv + 4, static_cast<std::uint32_t>(t.tv_usec)); }
    c.ret(res(ret));
}

// ---- signals and processes: the game has no business with these on Android; answer harmlessly ----
void h_bsd_signal(Call& c) { c.ret(0); }  // SIG_DFL
void h_sigaction(Call& c) { c.i32(); c.ptr(); gaddr old = c.ptr(); if (old) std::memset(g2h(old), 0, 16); c.ret(0); }
void h_raise(Call& c) { fatal("game raised signal %d (lr=%08x)", c.i32(), c.lr()); }
void h_kill(Call& c) {
    int pid = c.i32(), sig = c.i32();
    if (pid == ::getpid() && sig != 0) fatal("game sent signal %d to itself", sig);
    errno = EPERM;
    c.ret(res(-1));
}
void fail_with(Call& c, int e) { errno = e; c.ret(res(-1)); }
void h_fork(Call& c) { fail_with(c, EAGAIN); }
void h_execl(Call& c) { fail_with(c, ENOENT); }
void h_waitpid(Call& c) { fail_with(c, ECHILD); }
void h_perm(Call& c) { fail_with(c, EPERM); }
void h_pause(Call& c) { fail_with(c, EINTR); }
void h_alarm(Call& c) { c.ret(0); }
void h_getdtablesize(Call& c) { c.ret(1024); }
void h_getpwuid(Call& c) { c.ret(0); }
void h_getopt(Call& c) { fatal("game called getopt"); }

// ---- sockets: the game's servers are gone; fail fast instead of waiting for timeouts ----
void h_no_network(Call& c) { fail_with(c, ENETUNREACH); }
void h_no_socket(Call& c) { fail_with(c, EBADF); }
void h_getaddrinfo(Call& c) { c.ret(4); }  // EAI_FAIL in bionic's numbering
void h_freeaddrinfo(Call& c) {}
void h_null(Call& c) { c.ret(0); }
void h_inet_ntop(Call& c) {
    int af = c.i32(); const void* src = c.p<const void>(); gaddr dst = c.ptr(); std::uint32_t n = c.u32();
    c.ret(::inet_ntop(af, src, gp<char>(dst), n) ? dst : 0);
}

// ---- syslog and Android log ----
void h_openlog(Call& c) {}
void h_closelog(Call& c) {}
void h_syslog(Call& c) { int prio = c.i32(); const char* fmt = c.str(); std::string s = gformat(fmt, c); log_line(prio <= LOG_ERR ? Level::Error : Level::Info, "game-syslog", s.c_str()); }
Level android_level(int prio) {
    if (prio <= 3) return Level::Debug;
    if (prio == 4) return Level::Info;
    if (prio == 5) return Level::Warn;
    return Level::Error;
}
void h_android_log_print(Call& c) {
    int prio = c.i32(); const char* tag = c.str(); const char* fmt = c.str();
    std::string s = gformat(fmt, c);
    log_line(android_level(prio), tag ? tag : "game", s.c_str());
    c.ret(1);
}
void h_android_log_vprint(Call& c) {
    int prio = c.i32(); const char* tag = c.str(); const char* fmt = c.str(); VaList va{c.ptr()};
    std::string s = gformat(fmt, va);
    log_line(android_level(prio), tag ? tag : "game", s.c_str());
    c.ret(1);
}

int x_read(int fd, void* b, unsigned long n) { return static_cast<int>(::read(fd, b, n)); }
int x_write(int fd, const void* b, unsigned long n) { return static_cast<int>(::write(fd, b, n)); }
unsigned x_umask(unsigned mask) { return ::umask(static_cast<mode_t>(mask)); }  // bionic overloads umask

Registrar reg({
    {"open", h_open}, {"close", wrap<&::close>}, {"read", wrap<&x_read>}, {"write", wrap<&x_write>},
    {"lseek", h_lseek}, {"fcntl", h_fcntl}, {"ioctl", h_ioctl}, {"writev", h_writev}, {"dup2", wrap<&::dup2>},
    {"access", wrap<&::access>}, {"mkdir", wrap<&::mkdir>}, {"chmod", wrap<&::chmod>}, {"unlink", wrap<&::unlink>},
    {"chdir", wrap<&::chdir>}, {"umask", wrap<&x_umask>}, {"stat", h_stat}, {"fstat", h_fstat},
    {"opendir", h_opendir}, {"readdir", h_readdir}, {"closedir", h_closedir},
    {"mmap", h_mmap}, {"munmap", h_munmap},
    {"time", h_time}, {"gettimeofday", h_gettimeofday}, {"clock_gettime", h_clock_gettime},
    {"localtime", h_localtime}, {"gmtime", h_gmtime}, {"gmtime_r", h_gmtime_r}, {"strftime", h_strftime},
    {"wcsftime", h_wcsftime}, {"usleep", h_usleep}, {"select", h_select}, {"poll", wrap<&::poll>},
    {"bsd_signal", h_bsd_signal}, {"sigaction", h_sigaction}, {"raise", h_raise}, {"kill", h_kill},
    {"fork", h_fork}, {"execl", h_execl}, {"waitpid", h_waitpid}, {"setsid", h_perm}, {"setuid", h_perm},
    {"setgid", h_perm}, {"pause", h_pause}, {"alarm", h_alarm}, {"getdtablesize", h_getdtablesize},
    {"getpid", wrap<&::getpid>}, {"getppid", wrap<&::getppid>}, {"getuid", wrap<&::getuid>},
    {"geteuid", wrap<&::geteuid>}, {"getgid", wrap<&::getgid>}, {"getegid", wrap<&::getegid>},
    {"getpwuid", h_getpwuid}, {"gethostname", wrap<&::gethostname>}, {"getopt", h_getopt},
    {"socket", h_no_network}, {"socketpair", h_no_network}, {"connect", h_no_socket}, {"bind", h_no_socket},
    {"listen", h_no_socket}, {"accept", h_no_socket}, {"send", h_no_socket}, {"recv", h_no_socket},
    {"sendto", h_no_socket}, {"recvfrom", h_no_socket}, {"shutdown", h_no_socket}, {"setsockopt", h_no_socket},
    {"getsockopt", h_no_socket}, {"getpeername", h_no_socket}, {"getsockname", h_no_socket},
    {"getaddrinfo", h_getaddrinfo}, {"freeaddrinfo", h_freeaddrinfo}, {"gethostbyname", h_null},
    {"gethostbyaddr", h_null}, {"getservbyname", h_null}, {"inet_addr", wrap<&::inet_addr>},
    {"inet_pton", wrap<&::inet_pton>}, {"inet_ntop", h_inet_ntop},
    {"openlog", h_openlog}, {"closelog", h_closelog}, {"syslog", h_syslog},
    {"__android_log_print", h_android_log_print}, {"__android_log_vprint", h_android_log_vprint},
});

}  // namespace
}  // namespace phx
