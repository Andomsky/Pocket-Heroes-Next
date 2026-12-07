// pthread: guest threads run on host threads, each with its own guest stack and Jit.
// Guest mutexes and condition variables (4-byte words in 32-bit bionic) map to host objects by address.
#include <condition_variable>
#include <cerrno>
#include <cstring>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <unordered_map>

#include "../cpu.h"
#include "../imports.h"
#include "../log.h"

namespace phx {

namespace {

// ---- mutexes and condition variables ----
std::shared_mutex table_mu;
std::unordered_map<gaddr, std::unique_ptr<std::recursive_mutex>> mutexes;
std::unordered_map<gaddr, std::unique_ptr<std::condition_variable_any>> conds;

template <class T>
T& lookup(std::unordered_map<gaddr, std::unique_ptr<T>>& table, gaddr a) {
    {
        std::shared_lock<std::shared_mutex> lock(table_mu);
        auto it = table.find(a);
        if (it != table.end()) return *it->second;
    }
    std::unique_lock<std::shared_mutex> lock(table_mu);
    auto& slot = table[a];
    if (!slot) slot = std::make_unique<T>();
    return *slot;
}

template <class T>
void forget(std::unordered_map<gaddr, std::unique_ptr<T>>& table, gaddr a) {
    std::unique_lock<std::shared_mutex> lock(table_mu);
    table.erase(a);
}

// Every guest mutex is recursive on the host: a game never depends on deadlocking itself.
void h_mutex_init(Call& c) { gaddr m = c.ptr(); w32(m, 0); lookup(mutexes, m); c.ret(0); }
void h_mutex_destroy(Call& c) { forget(mutexes, c.ptr()); c.ret(0); }
void h_mutex_lock(Call& c) { lookup(mutexes, c.ptr()).lock(); c.ret(0); }
void h_mutex_unlock(Call& c) { lookup(mutexes, c.ptr()).unlock(); c.ret(0); }

void h_cond_init(Call& c) { lookup(conds, c.ptr()); c.ret(0); }
void h_cond_destroy(Call& c) { forget(conds, c.ptr()); c.ret(0); }
void h_cond_signal(Call& c) { lookup(conds, c.ptr()).notify_one(); c.ret(0); }
void h_cond_broadcast(Call& c) { lookup(conds, c.ptr()).notify_all(); c.ret(0); }
void h_cond_wait(Call& c) {
    gaddr cv = c.ptr(), m = c.ptr();
    auto& mutex = lookup(mutexes, m);
    lookup(conds, cv).wait(mutex);
    c.ret(0);
}

// ---- once ----
std::recursive_mutex once_mu;
void h_once(Call& c) {
    gaddr once = c.ptr(), fn = c.ptr();
    std::lock_guard<std::recursive_mutex> lock(once_mu);
    if (__atomic_load_n(gp<std::uint32_t>(once), __ATOMIC_ACQUIRE) == 0) {
        call_guest(fn, {});
        __atomic_store_n(gp<std::uint32_t>(once), 1u, __ATOMIC_RELEASE);
    }
    c.ret(0);
}

// ---- thread-specific data ----
std::mutex key_mu;
bool key_used[kMaxTlsKeys] = {};
gaddr key_dtor[kMaxTlsKeys] = {};

void h_key_create(Call& c) {
    gaddr out = c.ptr(), dtor = c.ptr();
    std::lock_guard<std::mutex> lock(key_mu);
    for (int k = 0; k < kMaxTlsKeys; k++) {
        if (!key_used[k]) {
            key_used[k] = true;
            key_dtor[k] = dtor;
            w32(out, static_cast<std::uint32_t>(k));
            c.ret(0);
            return;
        }
    }
    c.ret(EAGAIN);
}
void h_key_delete(Call& c) {
    std::uint32_t k = c.u32();
    std::lock_guard<std::mutex> lock(key_mu);
    if (k < kMaxTlsKeys) key_used[k] = false;
    c.ret(0);
}
void h_getspecific(Call& c) { std::uint32_t k = c.u32(); c.ret(k < kMaxTlsKeys ? self().keys[k] : 0); }
void h_setspecific(Call& c) {
    std::uint32_t k = c.u32(), v = c.u32();
    if (k >= kMaxTlsKeys) { c.ret(EINVAL); return; }
    self().keys[k] = v;
    c.ret(0);
}

void run_key_destructors(GuestThread& t) {
    for (int round = 0; round < 4; round++) {
        bool any = false;
        for (int k = 0; k < kMaxTlsKeys; k++) {
            gaddr dtor;
            {
                std::lock_guard<std::mutex> lock(key_mu);
                dtor = key_used[k] ? key_dtor[k] : 0;
            }
            std::uint32_t v = t.keys[k];
            if (dtor && v) {
                t.keys[k] = 0;
                call_guest(dtor, {v});
                any = true;
            }
        }
        if (!any) break;
    }
}

// ---- threads ----
struct ThreadRecord {
    std::thread host;
    std::uint32_t result = 0;
    bool detached = false;
};
std::mutex threads_mu;
std::unordered_map<std::uint32_t, std::shared_ptr<ThreadRecord>> threads;
std::uint32_t next_id = 0x100;

void h_attr_init(Call& c) { gaddr a = c.ptr(); std::memset(g2h(a), 0, 24); c.ret(0); }

void h_create(Call& c) {
    gaddr out = c.ptr(); c.ptr(); gaddr fn = c.ptr(); std::uint32_t arg = c.u32();
    auto rec = std::make_shared<ThreadRecord>();
    std::uint32_t id;
    {
        std::lock_guard<std::mutex> lock(threads_mu);
        id = next_id++;
        threads[id] = rec;
    }
    w32(out, id);
    rec->host = std::thread([rec, fn, arg] {
        GuestThread& t = self();
        std::uint32_t r = static_cast<std::uint32_t>(call_guest(fn, {arg}));
        if (t.exiting) r = t.exit_value;
        t.exiting = false;
        run_key_destructors(t);
        rec->result = r;
    });
    c.ret(0);
}
void h_join(Call& c) {
    std::uint32_t id = c.u32(); gaddr out = c.ptr();
    std::shared_ptr<ThreadRecord> rec;
    {
        std::lock_guard<std::mutex> lock(threads_mu);
        auto it = threads.find(id);
        if (it == threads.end()) { c.ret(ESRCH); return; }
        rec = it->second;
        threads.erase(it);
    }
    if (rec->host.joinable()) rec->host.join();
    if (out) w32(out, rec->result);
    c.ret(0);
}
void h_detach(Call& c) {
    std::uint32_t id = c.u32();
    std::lock_guard<std::mutex> lock(threads_mu);
    auto it = threads.find(id);
    if (it == threads.end()) { c.ret(ESRCH); return; }
    if (it->second->host.joinable()) it->second->host.detach();
    threads.erase(it);
    c.ret(0);
}
void h_exit(Call& c) {
    GuestThread& t = self();
    t.exit_value = c.u32();
    t.exiting = true;  // every nesting level returns; the thread body then finishes
}

Registrar reg({
    {"pthread_mutex_init", h_mutex_init}, {"pthread_mutex_destroy", h_mutex_destroy},
    {"pthread_mutex_lock", h_mutex_lock}, {"pthread_mutex_unlock", h_mutex_unlock},
    {"pthread_cond_init", h_cond_init}, {"pthread_cond_destroy", h_cond_destroy},
    {"pthread_cond_signal", h_cond_signal}, {"pthread_cond_broadcast", h_cond_broadcast},
    {"pthread_cond_wait", h_cond_wait}, {"pthread_once", h_once},
    {"pthread_key_create", h_key_create}, {"pthread_key_delete", h_key_delete},
    {"pthread_getspecific", h_getspecific}, {"pthread_setspecific", h_setspecific},
    {"pthread_attr_init", h_attr_init}, {"pthread_create", h_create}, {"pthread_join", h_join},
    {"pthread_detach", h_detach}, {"pthread_exit", h_exit},
});

}  // namespace
}  // namespace phx
