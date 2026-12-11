#!/usr/bin/env python3
import os, subprocess, sys

LAYERS = [
    ("vf_core",     "vf_core_obj",     0),
    ("vf_world",    "vf_world_obj",    1),
    ("vf_redstone", "vf_redstone_obj", 2),
    ("vf_physics",  "vf_physics_obj",  3),
    ("vf_render",   "vf_render_obj",   4),
    ("vf_app",      "vf_app_obj",      5),
]

def main():
    if len(sys.argv) < 3:
        print("Usage: check_arch_dag.py <build_dir> <src_dir>", file=sys.stderr)
        return 2
    build_dir, src_dir = sys.argv[1], sys.argv[2]

    defined = {}
    undefs = {}
    total_objs = 0

    for mod, tgt, rank in LAYERS:
        tdir = os.path.join(build_dir, "CMakeFiles", f"{tgt}.dir")
        if not os.path.isdir(tdir):
            print(f"[FAIL] Missing object directory for {tgt}: {tdir}", file=sys.stderr)
            return 1
        objs = []
        for root, _, files in os.walk(tdir):
            for fn in sorted(files):
                if fn.endswith(".o"):
                    objs.append(os.path.join(root, fn))
        if not objs:
            print(f"[FAIL] No .o files found in {tdir}", file=sys.stderr)
            return 1
        total_objs += len(objs)
        for full in objs:
            fn = os.path.basename(full)
            for ln in subprocess.check_output(["nm", "-g", "--defined-only", full], text=True).splitlines():
                p = ln.split()
                if len(p) >= 3:
                    defined[p[-1]] = (mod, rank, fn)
            undefs[(mod, rank, fn)] = [
                ln.split()[-1]
                for ln in subprocess.check_output(["nm", "-u", full], text=True).splitlines()
                if ln.split()
            ]

    viols = []
    for (smod, srank, sfn), syms in sorted(undefs.items()):
        for sym in syms:
            if sym in defined:
                dmod, drank, dfn = defined[sym]
                if srank < drank:
                    viols.append((smod, sfn, dmod, dfn, sym))

    if viols:
        print(f"[FAIL] Found {len(viols)} upward DAG violations across L0..L5:", file=sys.stderr)
        for smod, sfn, dmod, dfn, sym in viols:
            print(f"  VIOLATION: {smod}/{sfn} -> {dmod}/{dfn} ({sym})", file=sys.stderr)
        return 1

    # Report >500-line active files for Phase B-3 tracking (non-fatal until B-3 completes)
    over = []
    skip = {"vf_vk_spv.h", "vf_pantry_cubes.h"}
    for mod, _, _ in LAYERS:
        for sub in ("include", "src"):
            d = os.path.join(src_dir, mod, sub)
            if not os.path.isdir(d):
                continue
            for fn in sorted(os.listdir(d)):
                if fn in skip or not fn.endswith((".c", ".h")):
                    continue
                n = sum(1 for _ in open(os.path.join(d, fn), encoding="utf-8"))
                if n > 500:
                    over.append((n, f"{mod}/{sub}/{fn}"))
    over.sort(reverse=True)
    if over:
        print(f"[FAIL] Found {len(over)} active files exceeding 500-line cap:", file=sys.stderr)
        for n, rel in over:
            print(f"  {n:4d}  {rel}", file=sys.stderr)
        return 1

    print(f"[PASS] arch_dag_guard_test: 0 upward violations across {total_objs} object files (L0..L5), 0 active files > 500 lines.")
    return 0

if __name__ == "__main__":
    sys.exit(main())
