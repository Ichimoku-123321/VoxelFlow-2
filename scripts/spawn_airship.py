#!/usr/bin/env python3
"""Spawn a balanced, 6-connected, ready-to-fly 6-DOF VoxelFlow airship."""

from __future__ import annotations

import math
import sys
from vf_sdk import VFClient


def main() -> int:
    with VFClient() as vf:
        if len(sys.argv) >= 4:
            cx, cy, cz = int(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3])
        else:
            px, py, pz = vf.pos()
            cx = int(math.floor(px))
            cy = int(math.floor(py)) + 2
            cz = int(math.floor(pz)) + 8

        with vf.batch():
            vf.clear(cx - 4, cy - 1, cz - 4, cx + 4, cy + 7, cz + 5)

            # 6-connected cross deck (9 blocks) + glowstone nose marker + IMU
            vf.set(cx, cy, cz - 2, "glowstone")
            vf.set(cx, cy, cz - 1, "cobblestone")
            vf.set(cx, cy, cz,     "subspace_anchor")
            vf.set(cx, cy, cz + 1, "cobblestone")
            vf.set(cx, cy, cz + 2, "cobblestone")
            vf.set(cx - 2, cy, cz, "cobblestone")
            vf.set(cx - 1, cy, cz, "cobblestone")
            vf.set(cx + 1, cy, cz, "cobblestone")
            vf.set(cx + 2, cy, cz, "cobblestone")
            vf.set(cx - 1, cy, cz - 1, "imu_sensor")

            # Helm facing -Z (0): -Z=W/S thrust, +X=A/D yaw, -X=Space/Shift lift, +Z=LMB/RMB coupler
            vf.set(cx, cy + 1, cz, "helm", 0)

            # W/S channel (-Z) -> forward propeller
            vf.set(cx, cy + 1, cz - 1, "redstone_bus")
            vf.set(cx, cy + 1, cz - 2, "propeller", 0)

            # A/D channel (+X) -> stern yaw thruster
            vf.set(cx + 1, cy + 1, cz,     "redstone_bus")
            vf.set(cx + 2, cy + 1, cz,     "redstone_bus")
            vf.set(cx + 2, cy + 1, cz + 1, "redstone_bus")
            vf.set(cx + 2, cy + 1, cz + 2, "propeller", 3)

            # LMB/RMB channel (+Z) -> stern magnetic coupler
            vf.set(cx, cy + 1, cz + 1, "redstone_bus")
            vf.set(cx, cy + 1, cz + 2, "coupler", 1)

            # Space/Shift channel (-X) -> riser to 15-balloon envelope (+21% lift margin)
            vf.set(cx - 1, cy + 1, cz, "redstone_bus")
            for dy in range(1, 5):
                vf.set(cx - 2, cy + dy, cz, "redstone_bus")
            for dx, dz in [(-1, 0), (0, 0), (1, 0), (0, -1), (0, 1)]:
                vf.set(cx + dx, cy + 4, cz + dz, "redstone_bus")

            balloons_y4 = [
                (-2, -1), (-2, 1), (-1, -1), (-1, 1),
                (1, -1), (1, 1), (0, -2), (0, 2), (2, 0),
            ]
            for dx, dz in balloons_y4:
                vf.set(cx + dx, cy + 4, cz + dz, "lift_balloon")

            balloons_y5 = [(-2, 0), (-1, 0), (0, 0), (1, 0), (0, -1), (0, 1)]
            for dx, dz in balloons_y5:
                vf.set(cx + dx, cy + 5, cz + dz, "lift_balloon")

        bid = vf.body_detach(cx, cy, cz)
        if bid > 0:
            print(f"Airship body #{bid} ready at ({cx}, {cy}, {cz}) [DRYDOCK, 44 blk, 15 balloons].")
            print("Walk onto deck -> RMB anchor to launch -> RMB helm to fly!")
            return 0
        print(f"ERR: failed to detach airship at ({cx}, {cy}, {cz})")
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
