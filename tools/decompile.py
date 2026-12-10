"""Decompile functions of the game engine (ARM Thumb) with angr: python tools/decompile.py LIB SYMBOL... (mangled names).

Setup once (PyPI only, no GitHub needed): python3 -m venv ENV && ENV/bin/pip install angr
Run with ENV/bin/python -I. Loading takes ~20 s, so pass many symbols at once; each function needs up to ~20 s more.
The output is approximate C: check anything important against the disassembly (objdump), e.g. angr drops
branches now and then.
"""
import sys, logging
logging.getLogger("angr").setLevel(logging.ERROR)
logging.getLogger("cle").setLevel(logging.ERROR)
logging.getLogger("pyvex").setLevel(logging.ERROR)
import angr

lib = sys.argv[1]
p = angr.Project(lib, auto_load_libs=False, load_options={"main_opts": {"base_addr": 0}})
for name in sys.argv[2:]:
    sym = p.loader.find_symbol(name)
    if sym is None:
        print("// no symbol", name); continue
    addr = sym.rebased_addr
    cfg = p.analyses.CFGFast(function_starts=[addr], start_at_entry=False, normalize=True,
                             force_complete_scan=False, regions=[(addr & ~1, (addr & ~1) + 0x2000)])
    f = cfg.kb.functions.get(addr) or cfg.kb.functions.get(addr | 1) or cfg.kb.functions.get(addr & ~1)
    if f is None:
        print("// no function", name); continue
    try:
        d = p.analyses.Decompiler(f, cfg=cfg.model)
        print(d.codegen.text if d.codegen else "// no codegen")
    except Exception as e:
        print("// failed", name, e)
