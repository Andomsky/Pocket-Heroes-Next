#!/usr/bin/env python3
"""Generate Java stand-ins for the Linux test host from the patched APK's smali.

    gen_standins.py SMALI_DIR LIBGAME HAND_DIR OUT_DIR

Every Java class the engine names (found as a string in libgame), and every class with natives, gets a stand-in with the same
methods, fields and natives as the real class. Methods return 0, false, "" or null. Classes that
only appear in those signatures become empty classes.

HAND_DIR holds hand-written classes with the behaviour the game needs. A hand-written class the
engine names is completed: members it does not declare itself are added from the real class. All
classes, hand-written and generated, end up in OUT_DIR.
"""
import pathlib
import re
import sys

KEYWORDS = set("""abstract assert boolean break byte case catch char class const continue default do double
else enum extends final finally float for goto if implements import instanceof int interface long native new
package private protected public return short static strictfp super switch synchronized this throw throws
transient try void volatile while true false null""".split())
PRIMITIVES = {"Z": "boolean", "B": "byte", "C": "char", "S": "short", "I": "int", "J": "long", "F": "float",
              "D": "double", "V": "void"}
DEFAULTS = {"boolean": "false", "void": None, "java.lang.String": '""'}


def parse_types(desc):
    """Split a run of type descriptors into internal names ('I', 'Ljava/lang/String;', '[I')."""
    out, i = [], 0
    while i < len(desc):
        j = i
        while desc[j] == "[":
            j += 1
        j = desc.index(";", j) + 1 if desc[j] == "L" else j + 1
        out.append(desc[i:j])
        i = j
    return out


def java_type(t, classes):
    if t.startswith("["):
        return java_type(t[1:], classes) + "[]"
    if t in PRIMITIVES:
        return PRIMITIVES[t]
    name = t[1:-1]
    if name.startswith("java/"):
        return name.replace("/", ".").replace("$", ".")
    # Ours are top-level classes even when nested in the real code: a class named Outer$Inner has the
    # binary name JNI looks up.
    classes.add(name)
    return name.replace("/", ".")


def default_value(jt):
    if jt in DEFAULTS:
        return DEFAULTS[jt]
    if jt in PRIMITIVES.values():
        return "(%s) 0" % jt
    return "null"


def declared_names(java):
    """Names of the methods, constructors and fields a hand-written class declares."""
    mods = r"(?:(?:public|private|protected|static|final|native|synchronized|abstract)\s+)*"
    methods = re.findall(r"^\s*" + mods + r"(?:[\w.$<>\[\]]+\s+)?([\w$]+)\s*\([^)]*\)\s*[{;]", java, re.M)
    fields = re.findall(r"^\s*" + mods + r"[\w.$<>\[\]]+\s+([\w$]+)\s*[=;]", java, re.M)
    return set(methods) | set(fields)


def stand_in(smali, name, mentioned, skip=frozenset()):
    """Java source of a stand-in for class `name` from its smali text, and its members alone (for
    completing a hand-written class, which declares the names in `skip` itself)."""
    pkg, _, simple = name.rpartition("/")
    sup = re.search(r"^\.super L([^;]+);", smali, re.M).group(1)
    is_interface = re.search(r"^\.class [^\n]*\binterface\b", smali, re.M) is not None
    body, seen = [], set()
    for m in re.finditer(r"^\.field ([^\n]*?)(\S+):(\S+?)(?: = .*)?$", smali, re.M):
        mods, fname, ftype = m.groups()
        if fname in KEYWORDS or not re.fullmatch(r"[A-Za-z_$][\w$]*", fname) or fname in seen | skip:
            continue
        seen.add(fname)
        static = "static " if "static" in mods.split() else ""
        body.append("    public %s%s %s;" % (static, java_type(ftype, mentioned), fname))
    sigs = set()
    for m in re.finditer(r"^\.method ([^\n]*?)(\S+)\(([^)]*)\)(\S+)$", smali, re.M):
        mods, mname, params, ret = m.groups()
        mods = mods.split()
        if mname == "<clinit>" or "bridge" in mods or "synthetic" in mods:
            continue
        ptypes = [java_type(p, mentioned) for p in parse_types(params)]
        args = ", ".join("%s a%d" % (p, i) for i, p in enumerate(ptypes))
        if (mname, tuple(ptypes)) in sigs:
            continue  # same name and parameters, other return type: Java cannot say that
        sigs.add((mname, tuple(ptypes)))
        if mname == "<init>":
            if not is_interface and simple not in skip:
                body.append("    public %s(%s) {}" % (simple, args))
            continue
        if mname in KEYWORDS or not re.fullmatch(r"[A-Za-z_$][\w$]*", mname) or mname in skip:
            continue
        rtype = java_type(ret, mentioned)
        static = "static " if "static" in mods else ""
        if "native" in mods:
            body.append("    public %snative %s %s(%s);" % (static, rtype, mname, args))
            continue
        value = default_value(rtype)
        ret_stmt = "" if value is None else " return %s; " % value
        if is_interface and not static:
            body.append("    %s %s(%s);" % (rtype, mname, args))
        else:
            body.append("    public %s%s %s(%s) {%s}" % (static, rtype, mname, args, ret_stmt))
    if not is_interface and ("<init>", ()) not in sigs and simple not in skip:
        body.append("    public %s() {}" % simple)
    kind = "interface" if is_interface else "class"
    extends = "" if is_interface or sup == "java/lang/Object" else " extends " + sup.replace("/", ".")
    if extends and not sup.startswith("java/"):
        mentioned.add(sup)
    return "package %s;\n\npublic %s %s%s {\n%s\n}\n" % (
        pkg.replace("/", "."), kind, simple, extends, "\n".join(body)), body


def main(smali_dir, libgame, hand_dir, out_dir):
    smali_dir, hand_dir, out_dir = map(pathlib.Path, (smali_dir, hand_dir, out_dir))
    data = pathlib.Path(libgame).read_bytes()
    named = {m.decode() for m in re.findall(rb"(?<![\w/])((?:com|org|android)/[\w/$]+)\x00", data)}
    # and every class with natives: libphx.so registers the game's natives in them
    named |= {str(p.relative_to(smali_dir).with_suffix("")) for p in smali_dir.rglob("*.smali")
              if re.search(r"^\.method [^\n]*\bnative\b", p.read_text(errors="replace"), re.M)}
    named = sorted(named)
    hand = {str(p.relative_to(hand_dir).with_suffix("")): p.read_text() for p in hand_dir.rglob("*.java")}
    mentioned, written, completed = set(), set(), 0

    def write(name, text):
        path = out_dir / (name + ".java")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        written.add(name)

    for name in named:
        smali = smali_dir / (name + ".smali")
        if not smali.exists():
            continue
        if name in hand:
            java = hand[name]
            _, members = stand_in(smali.read_text(), name, mentioned, declared_names(java))
            end = java.rindex("}")
            hand[name] = java[:end] + "\n    // From the real class:\n" + "\n".join(members) + "\n" + java[end:]
            completed += 1
        else:
            write(name, stand_in(smali.read_text(), name, mentioned)[0])
    while True:  # empty classes for the types the stand-ins mention, and their own supertypes
        todo = sorted(mentioned - written - hand.keys() - {n for n in mentioned if n.startswith("java/")})
        if not todo:
            break
        for name in todo:
            pkg, _, simple = name.rpartition("/")
            write(name, "package %s;\n\npublic class %s {}\n" % (pkg.replace("/", "."), simple))
    generated = len(written)
    for name, java in hand.items():
        write(name, java)
    print("stand-ins: %d classes generated, %d hand-written (%d completed from the real class)"
          % (generated, len(hand), completed))


if __name__ == "__main__":
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    main(*sys.argv[1:])
