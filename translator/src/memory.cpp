#include "memory.h"

#include <sys/mman.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <map>
#include <mutex>

#include "log.h"

namespace phx {

std::uint8_t* g_base = nullptr;

namespace {

constexpr std::size_t kPage = 4096;
constexpr std::size_t kCommitStep = 16 << 20;  // heap address space is made writable in 16 MiB steps
constexpr std::uint32_t kMagic = 0xA110C8ED;
constexpr std::uint32_t kLarge = 0x80000000;
constexpr std::size_t kSlab = 64 << 10;

// Small blocks come in size classes; each block has an 8-byte header {class or large page count, magic}.
constexpr std::uint32_t kClasses[] = {
    16, 32, 48, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384, 448, 512, 640, 768, 896, 1024,
    1280, 1536, 1792, 2048, 2560, 3072, 3584, 4096, 5120, 6144, 7168, 8192, 10240, 12288, 16384,
    20480, 24576, 32768};
constexpr int kNumClasses = static_cast<int>(std::size(kClasses));

std::mutex mu;
gaddr bump = kHeapStart, committed = kHeapStart;
gaddr low_bump = kLowStart;
gaddr free_head[kNumClasses] = {};
std::map<gaddr, std::size_t> free_spans;  // page-aligned free spans, coalesced

[[noreturn]] void out_of_memory(std::size_t n) {
    fatal("guest heap exhausted (asked for %zu bytes)", n);
}

std::size_t round_page(std::size_t n) { return (n + kPage - 1) & ~(kPage - 1); }

gaddr take_pages_locked(std::size_t bytes) {
    for (auto it = free_spans.begin(); it != free_spans.end(); ++it) {
        if (it->second >= bytes) {
            gaddr a = it->first;
            std::size_t rest = it->second - bytes;
            free_spans.erase(it);
            if (rest) free_spans.emplace(a + bytes, rest);
            return a;
        }
    }
    if (std::uint64_t{bump} + bytes > kHeapEnd) out_of_memory(bytes);
    gaddr a = bump;
    bump += static_cast<gaddr>(bytes);
    while (committed < bump) {
        if (mprotect(g_base + committed, kCommitStep, PROT_READ | PROT_WRITE) != 0) out_of_memory(bytes);
        committed += kCommitStep;
    }
    return a;
}

void give_pages_locked(gaddr a, std::size_t bytes) {
    madvise(g_base + a, bytes, MADV_DONTNEED);  // anonymous private memory reads back as zeros
    auto next = free_spans.lower_bound(a);
    if (next != free_spans.end() && a + bytes == next->first) {
        bytes += next->second;
        next = free_spans.erase(next);
    }
    if (next != free_spans.begin()) {
        auto prev = std::prev(next);
        if (prev->first + prev->second == a) {
            prev->second += bytes;
            return;
        }
    }
    free_spans.emplace(a, bytes);
}

int class_of(std::size_t total) {
    int lo = 0, hi = kNumClasses;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (kClasses[mid] >= total) hi = mid; else lo = mid + 1;
    }
    return lo;  // kNumClasses when too large
}

}  // namespace

void memory_init() {
    void* p = mmap(nullptr, std::size_t{1} << 32, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) fatal("cannot reserve the 4 GiB guest address space");
    g_base = static_cast<std::uint8_t*>(p);
    auto rw = [](gaddr a, gaddr b) {
        if (mprotect(g_base + a, b - a, PROT_READ | PROT_WRITE) != 0) fatal("mprotect %08x-%08x failed", a, b);
    };
    rw(kLowStart, kLowEnd);
    rw(kImageBase, kImageEnd);
    rw(kHelperPage, kHelperPage + kPage);
}

gaddr galloc(std::size_t size) {
    std::size_t total = size + 8;
    std::lock_guard<std::mutex> lock(mu);
    int c = class_of(total);
    gaddr block;
    if (c < kNumClasses) {
        if (!free_head[c]) {
            std::uint32_t bs = kClasses[c];
            std::size_t slab = std::max<std::size_t>(kSlab, bs);
            gaddr s = take_pages_locked(slab);
            for (std::size_t off = slab / bs * bs; off >= bs; off -= bs) {
                gaddr b = s + static_cast<gaddr>(off - bs);
                w32(b, free_head[c]);
                free_head[c] = b;
            }
        }
        block = free_head[c];
        free_head[c] = r32(block);
        w32(block, static_cast<std::uint32_t>(c));
    } else {
        std::size_t bytes = round_page(total);
        block = take_pages_locked(bytes);
        w32(block, kLarge | static_cast<std::uint32_t>(bytes / kPage));
    }
    w32(block + 4, kMagic);
    return block + 8;
}

std::size_t gsize(gaddr p) {
    std::uint32_t h = r32(p - 8);
    if (r32(p - 4) != kMagic) fatal("heap corruption or foreign pointer at %08x", p);
    return (h & kLarge) ? (h & ~kLarge) * kPage - 8 : kClasses[h] - 8;
}

void gfree(gaddr p) {
    if (!p) return;
    gaddr block = p - 8;
    std::uint32_t h = r32(block);
    if (r32(block + 4) != kMagic) fatal("free of a bad pointer %08x", p);
    w32(block + 4, 0);
    std::lock_guard<std::mutex> lock(mu);
    if (h & kLarge) {
        give_pages_locked(block, (h & ~kLarge) * kPage);
    } else {
        w32(block, free_head[h]);
        free_head[h] = block;
    }
}

gaddr gcalloc(std::size_t n, std::size_t size) {
    if (size && n > SIZE_MAX / size) return 0;
    std::size_t total = n * size;
    gaddr p = galloc(total);
    std::memset(g2h(p), 0, total);
    return p;
}

gaddr grealloc(gaddr p, std::size_t size) {
    if (!p) return galloc(size);
    if (!size) { gfree(p); return 0; }
    std::size_t have = gsize(p);
    if (size <= have) return p;
    gaddr q = galloc(size);
    std::memcpy(g2h(q), g2h(p), have);
    gfree(p);
    return q;
}

gaddr gstrdup(const char* s) {
    std::size_t n = std::strlen(s) + 1;
    gaddr p = galloc(n);
    std::memcpy(g2h(p), s, n);
    return p;
}

gaddr gpages(std::size_t bytes) {
    std::lock_guard<std::mutex> lock(mu);
    return take_pages_locked(round_page(bytes));
}

void gpages_free(gaddr p, std::size_t bytes) {
    std::lock_guard<std::mutex> lock(mu);
    give_pages_locked(p, round_page(bytes));
}

gaddr lowalloc(std::size_t size, std::size_t align) {
    std::lock_guard<std::mutex> lock(mu);
    gaddr a = static_cast<gaddr>((low_bump + align - 1) & ~(align - 1));
    if (a + size > kLowEnd) fatal("low region exhausted");
    low_bump = a + static_cast<gaddr>(size);
    return a;
}

}  // namespace phx
