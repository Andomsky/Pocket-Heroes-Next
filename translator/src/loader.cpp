#include "loader.h"

#include <elf.h>

#include <cstring>

#include "cpu.h"
#include "imports.h"
#include "log.h"

namespace phx {

namespace {

constexpr std::uint32_t kRelArmAbs32 = 2, kRelArmGlobDat = 21, kRelArmJumpSlot = 22, kRelArmRelative = 23;

template <class T>
T read_at(const std::vector<std::uint8_t>& f, std::size_t off) {
    if (off + sizeof(T) > f.size()) fatal("truncated ELF file");
    T v;
    std::memcpy(&v, f.data() + off, sizeof(T));
    return v;
}

std::uint32_t elf_hash(const char* name) {
    std::uint32_t h = 0;
    for (auto p = reinterpret_cast<const unsigned char*>(name); *p; p++) {
        h = (h << 4) + *p;
        std::uint32_t g = h & 0xf0000000;
        h ^= g >> 24;
        h &= ~g;
    }
    return h;
}

}  // namespace

gaddr GuestLibrary::symbol(const char* name) const {
    std::uint32_t nbucket = r32(hash), nchain = r32(hash + 4);
    gaddr buckets = hash + 8, chains = buckets + nbucket * 4;
    for (std::uint32_t i = r32(buckets + elf_hash(name) % nbucket * 4); i && i < nchain; i = r32(chains + i * 4)) {
        auto* s = gp<Elf32_Sym>(symtab + i * sizeof(Elf32_Sym));
        if (s->st_shndx != SHN_UNDEF && std::strcmp(gstr(strtab + s->st_name), name) == 0) return base + s->st_value;
    }
    return 0;
}

namespace {
GuestLibrary g_described;  // symbols for describe_guest
}

void describe_guest(gaddr a, char* out, unsigned size) {
    const GuestLibrary& lib = g_described;
    gaddr addr = a & ~1u;
    if (!lib.hash || addr < lib.base || addr >= lib.end) {
        std::snprintf(out, size, "%08x", a);
        return;
    }
    std::uint32_t nchain = r32(lib.hash + 4);
    const char* best = nullptr;
    gaddr best_at = 0;
    for (std::uint32_t i = 1; i < nchain; i++) {
        auto* s = gp<Elf32_Sym>(lib.symtab + i * sizeof(Elf32_Sym));
        if (s->st_shndx == SHN_UNDEF || ELF32_ST_TYPE(s->st_info) != STT_FUNC) continue;
        gaddr at = lib.base + (s->st_value & ~1u);
        if (at <= addr && at >= best_at) {
            best_at = at;
            best = gstr(lib.strtab + s->st_name);
        }
    }
    if (best) std::snprintf(out, size, "libgame+0x%x (%s+0x%x)", addr - lib.base, best, addr - best_at);
    else std::snprintf(out, size, "libgame+0x%x", addr - lib.base);
}

GuestLibrary load_library(const std::vector<std::uint8_t>& f, gaddr base) {
    auto eh = read_at<Elf32_Ehdr>(f, 0);
    if (std::memcmp(eh.e_ident, ELFMAG, SELFMAG) != 0 || eh.e_ident[EI_CLASS] != ELFCLASS32 ||
        eh.e_machine != EM_ARM || eh.e_type != ET_DYN) {
        fatal("not a 32-bit ARM shared library");
    }
    GuestLibrary lib;
    lib.base = base;
    gaddr dynamic = 0;
    for (int i = 0; i < eh.e_phnum; i++) {
        auto ph = read_at<Elf32_Phdr>(f, eh.e_phoff + i * eh.e_phentsize);
        if (ph.p_type == PT_LOAD) {
            if (ph.p_offset + ph.p_filesz > f.size()) fatal("segment outside the file");
            gaddr at = base + ph.p_vaddr;
            if (at + ph.p_memsz > kImageEnd) fatal("library does not fit the image region");
            std::memcpy(g2h(at), f.data() + ph.p_offset, ph.p_filesz);
            std::memset(g2h(at + ph.p_filesz), 0, ph.p_memsz - ph.p_filesz);
            if (at + ph.p_memsz > lib.end) lib.end = at + ph.p_memsz;
        } else if (ph.p_type == PT_DYNAMIC) {
            dynamic = base + ph.p_vaddr;
        } else if (ph.p_type == PT_ARM_EXIDX) {
            lib.exidx = base + ph.p_vaddr;
            lib.exidx_count = ph.p_memsz / 8;
        }
    }
    if (!dynamic) fatal("no dynamic section");

    gaddr rel = 0, jmprel = 0, init_array = 0;
    std::uint32_t relsz = 0, pltrelsz = 0, init_arraysz = 0;
    for (gaddr d = dynamic;; d += 8) {
        std::int32_t tag = static_cast<std::int32_t>(r32(d));
        std::uint32_t val = r32(d + 4);
        if (tag == DT_NULL) break;
        switch (tag) {
        case DT_SYMTAB: lib.symtab = base + val; break;
        case DT_STRTAB: lib.strtab = base + val; break;
        case DT_HASH: lib.hash = base + val; break;
        case DT_REL: rel = base + val; break;
        case DT_RELSZ: relsz = val; break;
        case DT_JMPREL: jmprel = base + val; break;
        case DT_PLTRELSZ: pltrelsz = val; break;
        case DT_INIT_ARRAY: init_array = base + val; break;
        case DT_INIT_ARRAYSZ: init_arraysz = val; break;
        case DT_INIT: fatal("DT_INIT is not supported"); break;
        case DT_TEXTREL: fatal("text relocations are not supported"); break;
        default: break;
        }
    }
    if (!lib.symtab || !lib.strtab || !lib.hash) fatal("missing symbol tables");

    // Symbol value: our own definition first (the library is linked -Bsymbolic), otherwise a host import.
    auto resolve = [&](std::uint32_t sym_index) -> gaddr {
        auto* s = gp<Elf32_Sym>(lib.symtab + sym_index * sizeof(Elf32_Sym));
        if (s->st_shndx != SHN_UNDEF) return base + s->st_value;
        const char* name = gstr(lib.strtab + s->st_name);
        if (gaddr d = import_data(name)) return d;
        if (ELF32_ST_TYPE(s->st_info) == STT_OBJECT) {
            if (ELF32_ST_BIND(s->st_info) == STB_WEAK) return 0;
            fatal("imported data object %s has no host definition", name);
        }
        if (!has_import(name)) {
            if (ELF32_ST_BIND(s->st_info) == STB_WEAK) return 0;
            lib.missing.emplace_back(name);
        }
        return import_function(name);
    };

    auto apply = [&](gaddr table, std::uint32_t size) {
        for (gaddr p = table; p < table + size; p += 8) {
            gaddr where = base + r32(p);
            std::uint32_t info = r32(p + 4);
            std::uint32_t type = ELF32_R_TYPE(info), sym = ELF32_R_SYM(info);
            switch (type) {
            case kRelArmRelative: w32(where, r32(where) + base); break;
            case kRelArmAbs32: w32(where, r32(where) + resolve(sym)); break;
            case kRelArmGlobDat:
            case kRelArmJumpSlot: w32(where, resolve(sym)); break;
            default: fatal("unsupported relocation type %u at %08x", type, where);
            }
        }
    };
    if (rel) apply(rel, relsz);
    if (jmprel) apply(jmprel, pltrelsz);

    for (std::uint32_t i = 0; i < init_arraysz / 4; i++) lib.init_array.push_back(r32(init_array + i * 4));
    g_described = lib;
    return lib;
}

void run_constructors(const GuestLibrary& lib) {
    for (gaddr fn : lib.init_array) {
        if (fn == 0 || fn == 0xFFFFFFFF) continue;
        call_guest(fn, {});
    }
}

}  // namespace phx
