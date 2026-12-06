#!/usr/bin/env python3
import sys

KEYWORDS = (
    "[VoxelFlow]",
    "FATAL",
    "ERROR",
    "Exception",
    "Caused by:",
    "MixinApplyError",
    "BUILD FAILED",
    "BUILD SUCCESSFUL",
    "Task :compileJava",
    "Task :runClient",
    "error:",
)

for raw in sys.stdin:
    line = raw.rstrip("\n")
    if any(k in line for k in KEYWORDS):
        print(line, flush=True)
