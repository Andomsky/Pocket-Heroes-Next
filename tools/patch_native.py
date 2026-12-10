"""Patch bytes of the game's native library, lib/armeabi/libgame.so, in an apktool-decoded tree.

Usage: python3 -I tools/patch_native.py DECODED_DIR

Each patch names an exported function, an offset into it, the bytes found there and the bytes that
replace them.
If a symbol is missing or its bytes differ, the script stops: a different libgame.so is never patched
blindly. Running it again on an already patched library is fine.
"""
import struct
import sys
from pathlib import Path

LIB = "lib/armeabi/libgame.so"

# (symbol, offset into it, original bytes, replacement, why)
PATCHES = [
    (
        "_ZN11AndroidUtil15verifySignatureEv", 0,
        bytes.fromhex("f0b54746"),  # push {r4-r7, lr}; mov r7, r8
        bytes.fromhex("7047"),      # bx lr: return at once
        "the game compares the MD5 of the APK's signing certificate with the original one and quits when "
        "they differ; our builds are signed with our own key",
    ),
    (
        # UIAchieveLayer::onShare(CCObject*) + 0x28, in every build: Facebook is gone, so the share button
        # of an achievement goes straight on to DHFacebook::share, which Patch answers with success.
        # Only this call is changed: makeSureLogin itself stays, so "Invite" still reports no connection.
        "_ZN14UIAchieveLayer7onShareEPN7cocos2d8CCObjectE", 0x28,
        bytes.fromhex("fff722f9"),  # bl UIAchieveLayer::makeSureLogin()
        bytes.fromhex("0120c046"),  # movs r0, #1; nop: "logged in"
        "the share button of an achievement asked for a Facebook login first; the reward is now given "
        "without Facebook",
    ),
]


class PatchError(Exception):
    pass


def symbols(elf):
    """Exported function name -> (address without the Thumb bit) from .dynsym."""
    if elf[:4] != b"\x7fELF" or elf[4] != 1 or elf[5] != 1:
        raise PatchError("not a 32-bit little-endian ELF file")
    shoff, = struct.unpack_from("<I", elf, 0x20)
    shentsize, shnum = struct.unpack_from("<HH", elf, 0x2E)
    sections = [struct.unpack_from("<IIIIIIIIII", elf, shoff + i * shentsize) for i in range(shnum)]
    out = {}
    for sh in sections:
        if sh[1] != 11:  # SHT_DYNSYM
            continue
        strtab = sections[sh[6]]
        for off in range(sh[4], sh[4] + sh[5], 16):
            name_off, value, size, info, other, shndx = struct.unpack_from("<IIIBBH", elf, off)
            if info & 0xF != 2 or shndx == 0:  # defined functions only
                continue
            start = strtab[4] + name_off
            name = elf[start:elf.index(b"\0", start)].decode()
            out[name] = value & ~1
    return out


def file_offset(elf, addr):
    phoff, = struct.unpack_from("<I", elf, 0x1C)
    phentsize, phnum = struct.unpack_from("<HH", elf, 0x2A)
    for i in range(phnum):
        p_type, p_offset, p_vaddr, _, p_filesz, *_ = struct.unpack_from("<IIIIIIII", elf, phoff + i * phentsize)
        if p_type == 1 and p_vaddr <= addr < p_vaddr + p_filesz:  # PT_LOAD
            return p_offset + addr - p_vaddr
    raise PatchError(f"address {addr:#x} is not in the file")


def patch(path: Path):
    elf = bytearray(path.read_bytes())
    syms = symbols(elf)
    for name, at, original, replacement, why in PATCHES:
        if name not in syms:
            raise PatchError(f"{name} is not exported")
        off = file_offset(elf, syms[name] + at)
        now = bytes(elf[off:off + len(original)])
        patched = replacement + original[len(replacement):]
        if now == patched:
            continue
        if now != original:
            raise PatchError(f"{name}+{at:#x}: expected {original.hex()} but found {now.hex()}")
        elf[off:off + len(replacement)] = replacement
        print(f"libgame.so: {name}+{at:#x} patched ({why})")
    path.write_bytes(elf)


def main(argv):
    if len(argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    try:
        patch(Path(argv[1]) / LIB)
    except (PatchError, OSError) as e:
        print(f"patch_native: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
