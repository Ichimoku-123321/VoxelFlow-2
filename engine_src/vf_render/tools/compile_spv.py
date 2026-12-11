#!/usr/bin/env python3
import os
import shutil
import struct
import subprocess
import sys

def main():
    if len(sys.argv) < 3:
        print("Usage: compile_spv.py <shader_dir> <out_header>", file=sys.stderr)
        sys.exit(1)

    shader_dir = sys.argv[1]
    out_header = sys.argv[2]
    glslc = shutil.which("glslc")
    if not glslc:
        print("ERROR: glslc not found in PATH (install shaderc)", file=sys.stderr)
        sys.exit(1)

    files = sorted(f for f in os.listdir(shader_dir) if f.endswith((".vert", ".frag", ".comp")))
    lines = [
        "#ifndef VF_VK_SPV_H",
        "#define VF_VK_SPV_H",
        "#include <stdint.h>",
        "#include <stddef.h>",
        "#if defined(__GNUC__) || defined(__clang__)",
        "#define VF_SPV_UNUSED __attribute__((unused))",
        "#else",
        "#define VF_SPV_UNUSED",
        "#endif",
        ""
    ]

    for fn in files:
        src = os.path.join(shader_dir, fn)
        spv_tmp = os.path.join(os.path.dirname(out_header), fn + ".spv")
        subprocess.check_call([glslc, "--target-env=vulkan1.3", "-O", src, "-o", spv_tmp])
        with open(spv_tmp, "rb") as f:
            data = f.read()
        os.remove(spv_tmp)

        words = struct.unpack("<" + "I" * (len(data) // 4), data)
        sym = "spv_" + fn.replace(".", "_")
        lines.append(f"static const uint32_t VF_SPV_UNUSED {sym}[] = {{")
        for i in range(0, len(words), 8):
            chunk = ", ".join(f"0x{w:08x}u" for w in words[i:i+8])
            lines.append(f"    {chunk},")
        lines.append("};")
        lines.append(f"static const size_t VF_SPV_UNUSED {sym}_size = sizeof({sym});\n")

    lines.append("#endif /* VF_VK_SPV_H */")
    os.makedirs(os.path.dirname(out_header), exist_ok=True)
    with open(out_header, "w") as f:
        f.write("\n".join(lines) + "\n")
    print(f"[VoxelFlow][SPV] Compiled {len(files)} shaders -> {out_header}")

if __name__ == "__main__":
    main()
