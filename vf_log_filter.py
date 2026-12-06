#!/usr/bin/env python3
import sys

KEYWORDS = (
    "[VoxelFlow]", "> Task", "> Configure", "Starting a Gradle",
    "Downloading", "Remapping", "Decompiling", "BUILD ",
    "FATAL", "ERROR", "WARN", "Exception", "Caused by:",
    "MixinApplyError", "error:", "Loaded", "Initializing",
)

try:
    for raw in sys.stdin:
        line = raw.rstrip("\n")
        if any(k in line for k in KEYWORDS):
            print(line, flush=True)
except KeyboardInterrupt:
    pass
