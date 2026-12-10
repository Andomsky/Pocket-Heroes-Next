"""Disassembly of game functions with pc-relative literals resolved to strings or pointers.

  llvm-objdump -d --triple=thumbv7-linux-androideabi LIB > DIS   (once, ~1 min)
  annot.py LIB DIS SYMBOL...    SYMBOL as the disassembly names it (mangled), e.g. _ZN15UserDataManager4initEv

Each "ldr rN, [pc, #x]" followed by "add rN, pc" is annotated with the C string it points to, or with the
pointer it reads through (GOT entries: *"string"). Long helper names are shortened.
"""
import sys, struct, re, subprocess
lib, dis = sys.argv[1], sys.argv[2]
d = open(lib, 'rb').read()
phoff = struct.unpack_from('<I', d, 0x1c)[0]; n = struct.unpack_from('<H', d, 0x2c)[0]
segs = []
for i in range(n):
    t, off, va, pa, fsz = struct.unpack_from('<5I', d, phoff + i * 32)
    if t == 1: segs.append((va, off, fsz))
def rd(va, size):
    for v, o, s in segs:
        if v <= va < v + s: return d[o + va - v:o + va - v + size]
def u32(va):
    b = rd(va, 4); return struct.unpack('<I', b)[0] if b and len(b) == 4 else None
def cstr(va):
    b = rd(va, 120)
    if not b or 0 not in b: return None
    s = b[:b.index(0)]
    if len(s) < 2 or any(c < 32 or c > 126 for c in s): return None
    return s.decode()
lines = open(dis).read().split('\n')
for sym in sys.argv[3:]:
    start = None
    for i, l in enumerate(lines):
        if l.endswith('<%s>:' % sym): start = i; break
    if start is None: print('no', sym); continue
    body = []
    for l in lines[start:]:
        if not l.strip(): break
        body.append(l)
    lit = {}
    out = []
    for l in body:
        m = re.match(r'\s+([0-9a-f]+):\s+\S+(?: \S+)?\s+ldr\s+(r\d+), \[pc, #0x[0-9a-f]+\]\s+@ 0x([0-9a-f]+)', l)
        note = ''
        if m:
            lit[m.group(2)] = u32(int(m.group(3), 16))
        m2 = re.match(r'\s+([0-9a-f]+):\s+\S+\s+add\s+(r\d+), pc', l)
        if m2 and m2.group(2) in lit and lit[m2.group(2)] is not None:
            a = int(m2.group(1), 16)
            t = (a + 4 + lit[m2.group(2)]) & 0xffffffff
            s = cstr(t)
            if s: note = '   ; "%s"' % s
            else:
                p = u32(t)
                s2 = cstr(p) if p else None
                note = '   ; -> %#x%s' % (t, (' *"%s"' % s2) if s2 else '')
        out.append(l + note)
    txt = subprocess.run(['c++filt'], input='\n'.join(out), capture_output=True, text=True).stdout
    txt = re.sub(r'<umeng::JniHelper[^>]*>', '<helper>', txt)
    txt = re.sub(r'<void std::__convert_to_v[^>]*>', '<strhelper>', txt)
    txt = re.sub(r' @ imm = #[-0-9a-fx]+', '', txt)
    print(txt)
