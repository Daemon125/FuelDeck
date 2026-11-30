#!/usr/bin/env python3
"""Emit link stubs for the BMW framework libraries from framework-fingerprint.json.

The plugin links against these stubs only to satisfy the linker; the stub bodies
never ship. The real framework on the head unit resolves the symbols at dlopen,
matched by soname. So the stub just has to export every symbol under the correct
soname. Compile each emitted .c with the QNX toolchain (commands printed below).
"""
import argparse
import json
import os
import re
import sys

IDENT = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")


def emit(libname, spec):
    funcs = list(spec.get("functions", {}))
    data = list(spec.get("objects", {})) + list(spec.get("vtables", {}))
    bad = [s for s in funcs + data if not IDENT.match(s)]
    if bad:
        sys.exit(f"{libname}: symbol not a valid C identifier, needs asm fallback: {bad[:3]}")

    lines = [f"/* generated link stub for {libname}; bodies never ship */"]
    for s in funcs:
        lines.append(f"void {s}(void) {{}}")
    for s in data:
        lines.append(f"void *{s}[64];")
    return "\n".join(lines) + "\n", len(funcs), len(data)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--fingerprint", default="framework-fingerprint.json")
    ap.add_argument("--out-dir", default=".")
    args = ap.parse_args()

    os.makedirs(args.out_dir, exist_ok=True)
    d = json.load(open(args.fingerprint))
    total = 0
    for libname, spec in d["frameworks"].items():
        src, nf, nd = emit(libname, spec)
        base = libname.replace(".so", "")
        path = f"{args.out_dir}/stub_{base}.c"
        open(path, "w").write(src)
        total += nf + nd
        print(f"{path}: {nf} functions + {nd} data symbols")
        print(f"  compile: qcc -V4.4.2,gcc_ntoarmv7le_gpp -shared -fPIC "
              f"-Wl,-soname,{libname} -o {base}.so stub_{base}.c")
    print(f"total {total} symbols across {len(d['frameworks'])} stubs")


if __name__ == "__main__":
    main()
