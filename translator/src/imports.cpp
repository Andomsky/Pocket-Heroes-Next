#include "imports.h"

#include <cstdio>
#include <cstdlib>

#include "loader.h"
#include "log.h"

#include <cerrno>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "log.h"

namespace phx {

namespace {

constexpr std::size_t kMaxImports = 8192;  // stubs are fixed 8-byte slots; the table never reallocates
constexpr std::uint32_t kSvc = 0xEF000000;  // ARM "svc #imm24"
constexpr std::uint32_t kBxLr = 0xE12FFF1E;

struct Registry {
    std::mutex mu;
    std::unordered_map<std::string, Handler> functions;
    std::unordered_map<std::string, gaddr (*)()> data_makers;
    std::unordered_map<std::string, gaddr> data;
    std::unordered_map<std::string, std::uint32_t> index_of;
    std::vector<std::string> names;
    std::vector<Handler> handlers;
    gaddr stubs = 0;
};

Registry& reg() {
    static Registry r;
    return r;
}

[[noreturn]] void unimplemented(Call& c) {
    fatal("libgame called %s, which the translator does not provide (lr=%08x)", import_name(c.index), c.lr());
}

}  // namespace

Registrar::Registrar(std::initializer_list<ImportDef> functions, std::initializer_list<DataDef> data) {
    Registry& r = reg();
    for (auto& f : functions) {
        if (!r.functions.emplace(f.name, f.fn).second) fatal("import %s registered twice", f.name);
    }
    for (auto& d : data) {
        if (!r.data_makers.emplace(d.name, d.make).second) fatal("data import %s registered twice", d.name);
    }
}

bool has_import(const char* name) {
    Registry& r = reg();
    return r.functions.count(name) || r.data_makers.count(name);
}

gaddr import_function(const char* name) {
    Registry& r = reg();
    std::lock_guard<std::mutex> lock(r.mu);
    auto it = r.index_of.find(name);
    if (it != r.index_of.end()) return r.stubs + it->second * 8;
    if (!r.stubs) {
        r.stubs = lowalloc(kMaxImports * 8, 8);
        r.handlers.reserve(kMaxImports);
        r.names.reserve(kMaxImports);
    }
    std::uint32_t i = static_cast<std::uint32_t>(r.handlers.size());
    if (i >= kMaxImports) fatal("too many imports");
    auto f = r.functions.find(name);
    r.handlers.push_back(f != r.functions.end() ? f->second : &unimplemented);
    r.names.emplace_back(name);
    r.index_of.emplace(name, i);
    gaddr stub = r.stubs + i * 8;
    w32(stub, kSvc | i);
    w32(stub + 4, kBxLr);
    return stub;
}

gaddr import_data(const char* name) {
    Registry& r = reg();
    std::lock_guard<std::mutex> lock(r.mu);
    auto it = r.data.find(name);
    if (it != r.data.end()) return it->second;
    auto m = r.data_makers.find(name);
    if (m == r.data_makers.end()) return 0;
    gaddr a = m->second();
    r.data.emplace(name, a);
    return a;
}

const char* import_name(std::uint32_t index) {
    Registry& r = reg();
    return index < r.names.size() ? r.names[index].c_str() : "?";
}

namespace {
thread_local Call* t_call = nullptr;

// Where the guest was: the caller of the current import and the return addresses found on its stack.
void guest_context(char* out, unsigned size) {
    Call* c = t_call;
    if (!c || size < 64) {
        if (size) out[0] = 0;
        return;
    }
    guest_where_at(c->lr(), c->sp(), out, size);
}
}  // namespace

void guest_where_at(gaddr lr, gaddr sp, char* out, unsigned size) {
    char where[160];
    describe_guest(lr, where, sizeof where);
    int n = std::snprintf(out, size, "guest caller: %s\nguest stack:", where);
    gaddr top = self().stack_top;
    int found = 0;
    for (gaddr a = sp; a + 4 <= top && a < sp + 2048 && found < 16 && n > 0 && static_cast<unsigned>(n) < size; a += 4) {
        std::uint32_t w = r32(a);
        if (!(w & 1) || w < kImageBase || w >= kImageEnd) continue;  // Thumb return addresses are odd
        describe_guest(w, where, sizeof where);
        n += std::snprintf(out + n, size - n, "\n  %s", where);
        found++;
    }
}

namespace {
[[maybe_unused]] const bool g_context_hook = (set_fatal_context(&guest_context), true);
}  // namespace

void guest_where(char* out, unsigned size) { guest_context(out, size); }

void dispatch_import(Call& c) {
    Call* outer = t_call;
    t_call = &c;
    Registry& r = reg();
    // handlers never reallocates (reserved up front), so reading it without the lock is safe.
    Handler h = r.handlers[c.index];
    GuestThread& t = self();
    errno = static_cast<int>(r32(t.errno_addr));  // ARM and host Linux share errno numbers
    static const bool trace = std::getenv("PHX_TRACE_IMPORTS") != nullptr;  // debugging aid
    if (trace) {
        log(Level::Debug, "-> %s(%08x, %08x, %08x, %08x) lr=%08x", import_name(c.index), c.r[0], c.r[1], c.r[2],
            c.r[3], c.lr());
    }
    h(c);
    if (trace) log(Level::Debug, "<- %s = %08x", import_name(c.index), c.r[0]);
    w32(t.errno_addr, static_cast<std::uint32_t>(errno));
    t_call = outer;
}

}  // namespace phx
