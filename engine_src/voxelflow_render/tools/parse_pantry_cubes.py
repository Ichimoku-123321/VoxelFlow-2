#!/usr/bin/env python3
"""
VoxelFlow Pantry Parser — Category 1/20: CUBE (Full Cubes)
Reads Minecraft 26.3 client.jar directly (ZIP) and emits a pure C11 DOD header
(vf_pantry_cubes.h) containing ONLY resource path strings and flat 48-byte
vf_block_def_t records. Zero Mojang textures/binaries are copied.

Usage:
    python3 parse_pantry_cubes.py <path/to/client.jar> <out/vf_pantry_cubes.h>
"""

import json
import os
import re
import sys
import zipfile

# Built-in texture layers 0..14 are reserved by the core engine:
#   0: stone, 1: dirt, 2: cobblestone, 3..12: destroy_stage_0..9, 13: sand, 14: torch
RESERVED_TEX_PATHS = [
    "textures/block/stone.png",
    "textures/block/dirt.png",
    "textures/block/cobblestone.png",
    "textures/block/destroy_stage_0.png",
    "textures/block/destroy_stage_1.png",
    "textures/block/destroy_stage_2.png",
    "textures/block/destroy_stage_3.png",
    "textures/block/destroy_stage_4.png",
    "textures/block/destroy_stage_5.png",
    "textures/block/destroy_stage_6.png",
    "textures/block/destroy_stage_7.png",
    "textures/block/destroy_stage_8.png",
    "textures/block/destroy_stage_9.png",
    "textures/block/sand.png",
    "textures/block/torch.png",
]

# Built-in block IDs 0..5 are reserved for save compatibility
RESERVED_BLOCKS = ["air", "dirt", "cobblestone", "stone", "sand", "torch"]

# Blocks that belong to Categories 2..8 (excluded from Category 1: CUBE)
EXCLUDE_EXACT = {
    "air", "cave_air", "void_air", "barrier", "structure_void", "light",
    "sand", "red_sand", "gravel", "suspicious_sand", "suspicious_gravel",
    "anvil", "chipped_anvil", "damaged_anvil", "dragon_egg",
    "chest", "trapped_chest", "ender_chest", "barrel", "crafting_table",
    "furnace", "blast_furnace", "smoker", "stonecutter", "smithing_table",
    "cartography_table", "fletching_table", "loom", "brewing_stand", "beacon",
    "hopper", "dispenser", "dropper", "crafter", "observer", "jukebox",
    "bookshelf", "chiseled_bookshelf", "lectern", "composter", "cauldron",
    "glowstone", "sea_lantern", "shroomlight", "redstone_lamp",
    "jack_o_lantern", "ochre_froglight", "verdant_froglight", "pearlescent_froglight",
    "tnt", "target", "redstone_block", "note_block", "piston", "sticky_piston",
    "command_block", "chain_command_block", "repeating_command_block",
    "structure_block", "jigsaw", "spawner", "trial_spawner", "vault",
    "water", "lava", "powder_snow", "frosted_ice", "fire", "soul_fire",
    "cactus", "cake", "farmland", "dirt_path", "soul_sand",
    "sculk_sensor", "calibrated_sculk_sensor", "sculk_shrieker",
}

EXCLUDE_SUFFIXES = (
    "_concrete_powder", "_shulker_box", "_leaves", "_slab", "_stairs",
    "_fence", "_fence_gate", "_wall", "_door", "_trapdoor", "_button",
    "_pressure_plate", "_carpet", "_pane", "_bars", "_sign", "_hanging_sign",
    "_bed", "_banner", "_candle", "_lantern", "_torch", "_sapling",
    "_coral", "_coral_fan", "_rail", "_head", "_skull", "_pot", "_bulb",
    "_grate", "_glass", "_stained_glass",
)

# Parent models that guarantee a full 1x1x1 cube
CUBE_PARENTS = {
    "block/cube",
    "block/cube_all",
    "block/cube_mirrored_all",
    "block/cube_column",
    "block/cube_column_horizontal",
    "block/cube_column_uv_locked_x",
    "block/cube_column_uv_locked_y",
    "block/cube_column_uv_locked_z",
    "block/cube_bottom_top",
    "block/cube_top",
    "block/cube_directional",
    "block/orientable",
    "block/orientable_with_bottom",
    "block/orientable_vertical",
    "block/grass_block",
    "block/template_glazed_terracotta",
    "block/tinted_cube_all",
}

# Exact hardness (in 60 TPS ticks; vanilla hardness * 60) & special physics overrides
HARDNESS_OVERRIDES = {
    "bedrock":          (0xFFFF, 36000),
    "reinforced_deepslate": (3300, 12000),
    "obsidian":         (3000, 12000),
    "crying_obsidian":  (3000, 12000),
    "netherite_block":  (3000, 12000),
    "ancient_debris":   (1800, 12000),
    "diamond_block":    (300, 60),
    "emerald_block":    (300, 60),
    "iron_block":       (300, 60),
    "gold_block":       (180, 60),
    "copper_block":     (180, 60),
    "coal_block":       (300, 60),
    "lapis_block":      (180, 30),
    "deepslate":        (180, 60),
    "cobbled_deepslate":(210, 60),
    "stone":            (90, 60),
    "cobblestone":      (120, 60),
    "dirt":             (30, 5),
    "grass_block":      (36, 6),
    "ice":              (30, 5),
    "packed_ice":       (30, 5),
    "blue_ice":         (168, 28),
    "slime_block":      (10, 0),
    "honey_block":      (10, 0),
    "netherrack":       (24, 4),
    "end_stone":        (180, 90),
    "clay":             (36, 6),
    "snow_block":       (12, 2),
    "moss_block":       (6, 1),
    "pale_moss_block":  (6, 1),
}

# Bitflags matching vf_stone_world.h
F_SOLID         = 1 << 0
F_OPAQUE        = 1 << 1
F_GRAVITY       = 1 << 2
F_NEEDS_SUPPORT = 1 << 3
F_EMITS_LIGHT   = 1 << 4
F_CUSTOM_MODEL  = 1 << 5
F_TINT_BIOME    = 1 << 6
F_FLUID         = 1 << 7
F_SHADOW_OPAQUE = 1 << 8
F_REQUIRES_TOOL = 1 << 9
F_METALLIC      = 1 << 10
F_OXIDIZES      = 1 << 11

TOOL_PICKAXE = 1 << 0
TOOL_AXE     = 1 << 1
TOOL_SHOVEL  = 1 << 2
TOOL_HOE     = 1 << 3
TOOL_SHEARS  = 1 << 4
TOOL_SWORD   = 1 << 5

ORIENT_NONE   = 0
ORIENT_AXIS   = 1
ORIENT_HORIZ4 = 2

SOUND_STONE     = 0
SOUND_DIRT      = 1
SOUND_GRASS     = 2
SOUND_WOOD      = 3
SOUND_SAND      = 4
SOUND_GRAVEL    = 5
SOUND_METAL     = 6
SOUND_GLASS     = 7
SOUND_WOOL      = 8
SOUND_SNOW      = 9
SOUND_SLIME     = 10
SOUND_NETHER    = 11
SOUND_COPPER    = 12
SOUND_AMETHYST  = 13
SOUND_MOSS      = 14
SOUND_DEEPSLATE = 15


def strip_ns(s: str) -> str:
    return s.split(":", 1)[1] if ":" in s else s


def read_json(zf: zipfile.ZipFile, path: str):
    try:
        with zf.open(path) as f:
            return json.load(f)
    except KeyError:
        return None


def load_tag_recursive(zf: zipfile.ZipFile, tag_name: str, seen=None) -> set:
    if seen is None:
        seen = set()
    tag_name = strip_ns(tag_name)
    if tag_name in seen:
        return set()
    seen.add(tag_name)
    data = read_json(zf, f"data/minecraft/tags/block/{tag_name}.json")
    if not data:
        return set()
    out = set()
    for val in data.get("values", []):
        entry = val["id"] if isinstance(val, dict) else val
        if entry.startswith("#"):
            out |= load_tag_recursive(zf, entry[1:], seen)
        else:
            out.add(strip_ns(entry))
    return out


class ModelResolver:
    def __init__(self, zf: zipfile.ZipFile):
        self.zf = zf
        self.cache = {}

    def resolve(self, model_name: str):
        model_name = strip_ns(model_name)
        if model_name in self.cache:
            return self.cache[model_name]
        data = read_json(self.zf, f"assets/minecraft/models/{model_name}.json")
        if not data:
            self.cache[model_name] = None
            return None

        textures = {}
        parents = []
        elements = data.get("elements")
        parent = data.get("parent")
        if parent:
            p_clean = strip_ns(parent)
            parents.append(p_clean)
            p_res = self.resolve(p_clean)
            if p_res:
                textures.update(p_res["textures"])
                parents.extend(p_res["parents"])
                if elements is None:
                    elements = p_res["elements"]

        textures.update(data.get("textures", {}))
        res = {"textures": textures, "parents": parents, "elements": elements}
        self.cache[model_name] = res
        return res

    def resolve_tex(self, textures: dict, key: str):
        cur = key
        for _ in range(8):
            if cur in textures:
                val = textures[cur]
                if isinstance(val, dict):
                    val = val.get("sprite") or val.get("texture") or val.get("id") or ""
                if not isinstance(val, str) or not val:
                    return None
                if val.startswith("#"):
                    cur = val[1:]
                else:
                    return strip_ns(val)
            else:
                return None
        return None


def is_full_cube_model(resolved: dict) -> bool:
    if not resolved:
        return False
    for p in resolved["parents"]:
        if p in CUBE_PARENTS:
            return True
    elems = resolved.get("elements")
    if elems and len(elems) == 1:
        e = elems[0]
        if e.get("from") == [0, 0, 0] and e.get("to") == [16, 16, 16]:
            return True
    return False


def extract_6_faces(resolver: ModelResolver, resolved: dict):
    """
    Returns (faces[6], tint_mask) in VoxelFlow face order:
      0:+Z(south), 1:-Z(north), 2:+X(east), 3:-X(west), 4:+Y(up), 5:-Y(down)
    """
    tex = resolved["textures"]
    # Try explicit element faces first (also captures tintindex!)
    face_map = {
        "south": 0, "north": 1, "east": 2, "west": 3, "up": 4, "down": 5
    }
    faces = [None] * 6
    tint_mask = 0

    elems = resolved.get("elements")
    if elems:
        # Take base cube element (first [0,0,0]..[16,16,16])
        for e in elems:
            if e.get("from") == [0, 0, 0] and e.get("to") == [16, 16, 16]:
                ef = e.get("faces", {})
                for fname, idx in face_map.items():
                    if fname in ef:
                        fobj = ef[fname]
                        tref = fobj.get("texture", "")
                        if isinstance(tref, dict):
                            tref = tref.get("sprite") or tref.get("texture") or tref.get("id") or ""
                        if isinstance(tref, str) and tref.startswith("#"):
                            tval = resolver.resolve_tex(tex, tref[1:])
                        else:
                            tval = strip_ns(tref) if tref else None
                        if tval and faces[idx] is None:
                            faces[idx] = tval
                        if "tintindex" in fobj and fobj["tintindex"] >= 0:
                            tint_mask |= (1 << idx)

    # Fallback to standard parent texture keys
    fallback_keys = [
        ("south", "side", "front", "all", "pattern"),
        ("north", "side", "front", "all", "pattern"),
        ("east",  "side", "all", "pattern"),
        ("west",  "side", "all", "pattern"),
        ("up",    "top",  "end", "all", "pattern"),
        ("down",  "bottom", "end", "all", "pattern"),
    ]
    for idx, keys in enumerate(fallback_keys):
        if faces[idx] is None:
            for k in keys:
                tval = resolver.resolve_tex(tex, k)
                if tval:
                    faces[idx] = tval
                    break

    # Final fallback: any texture in dict
    any_tex = next((v for v in faces if v is not None), None)
    if any_tex is None:
        for k in tex:
            if k != "particle":
                any_tex = resolver.resolve_tex(tex, k)
                if any_tex:
                    break
    if any_tex is None:
        return None, 0
    faces = [f if f else any_tex for f in faces]
    return faces, tint_mask


def rotate_faces_axis(faces_y: list, axis: str) -> list:
    # faces_y: 0:+Z, 1:-Z, 2:+X, 3:-X, 4:+Y(end), 5:-Y(end)
    side = faces_y[0]
    end  = faces_y[4]
    if axis == "x":
        return [side, side, end, end, side, side]
    if axis == "z":
        return [end, end, side, side, side, side]
    return list(faces_y)


def parse_loot_drop(zf: zipfile.ZipFile, blk_name: str):
    data = read_json(zf, f"data/minecraft/loot_table/blocks/{blk_name}.json")
    if not data:
        return blk_name, 1, 1
    pools = data.get("pools", [])
    if not pools:
        return None, 0, 0
    # Walk entries to find primary non-silk-touch item drop
    def find_item(entries):
        for e in entries:
            etype = strip_ns(e.get("type", ""))
            if etype == "item":
                return strip_ns(e.get("name", blk_name))
            if etype == "alternatives":
                # Usually [silk_touch, normal_drop]; prefer last child for normal drop
                children = e.get("children", [])
                for ch in reversed(children):
                    res = find_item([ch])
                    if res:
                        return res
            if "children" in e:
                res = find_item(e["children"])
                if res:
                    return res
        return None

    item = find_item(pools[0].get("entries", []))
    return (item if item else blk_name), 1, 1


def classify_material(name: str, tool_mask: int):
    """Returns (hardness_ticks, blast_res, friction_q8, roughness_q8, sound_group, is_metallic)"""
    if name in HARDNESS_OVERRIDES:
        h, br = HARDNESS_OVERRIDES[name]
    elif "deepslate" in name:
        h, br = 180, 60
    elif "ore" in name:
        h, br = 180, 30
    elif "wool" in name:
        h, br = 48, 8
    elif "planks" in name or "log" in name or "wood" in name or "stem" in name or "hyphae" in name:
        h, br = 120, 20
    elif "terracotta" in name or "concrete" in name:
        h, br = 90, 20
    elif "copper" in name:
        h, br = 180, 60
    elif tool_mask & TOOL_SHOVEL:
        h, br = 30, 5
    elif tool_mask & TOOL_AXE:
        h, br = 120, 20
    elif tool_mask & TOOL_HOE:
        h, br = 30, 5
    else:
        h, br = 90, 60

    # Friction (255 = 1.0; vanilla default ~0.60 -> 153, dirt ~0.85 -> 217, ice -> 40)
    if "blue_ice" in name:
        fric = 25
    elif "ice" in name:
        fric = 40
    elif "slime" in name or "honey" in name:
        fric = 230
    elif tool_mask & TOOL_SHOVEL:
        fric = 210
    else:
        fric = 160

    # PBR roughness & metallic
    metallic = False
    if any(k in name for k in ("iron_", "gold_", "copper", "netherite_", "raw_iron", "raw_gold", "raw_copper")):
        rough = 48 if "oxidized" not in name and "weathered" not in name else 140
        metallic = True
        snd = SOUND_COPPER if "copper" in name else SOUND_METAL
    elif any(k in name for k in ("diamond_", "emerald_", "amethyst", "ice", "obsidian", "quartz", "polished_")):
        rough = 55
        snd = SOUND_AMETHYST if "amethyst" in name else (SOUND_GLASS if "ice" in name else SOUND_STONE)
    elif "wool" in name:
        rough = 248
        snd = SOUND_WOOL
    elif "moss" in name:
        rough = 242
        snd = SOUND_MOSS
    elif "snow" in name:
        rough = 225
        snd = SOUND_SNOW
    elif "slime" in name or "honey" in name:
        rough = 70
        snd = SOUND_SLIME
    elif "deepslate" in name:
        rough = 215
        snd = SOUND_DEEPSLATE
    elif "nether" in name or "basalt" in name or "blackstone" in name:
        rough = 225
        snd = SOUND_NETHER
    elif tool_mask & TOOL_AXE:
        rough = 205
        snd = SOUND_WOOD
    elif "grass" in name or "mycelium" in name or "podzol" in name:
        rough = 238
        snd = SOUND_GRASS
    elif tool_mask & TOOL_SHOVEL:
        rough = 240
        snd = SOUND_DIRT
    else:
        rough = 220
        snd = SOUND_STONE

    return h, br, fric, rough, snd, metallic


def main():
    if len(sys.argv) < 3:
        print("Usage: parse_pantry_cubes.py <client.jar> <out_header.h>", file=sys.stderr)
        sys.exit(1)

    jar_path = sys.argv[1]
    out_path = sys.argv[2]

    with zipfile.ZipFile(jar_path, "r") as zf:
        # Load mineable & tier tags
        t_pick   = load_tag_recursive(zf, "mineable/pickaxe")
        t_axe    = load_tag_recursive(zf, "mineable/axe")
        t_shovel = load_tag_recursive(zf, "mineable/shovel")
        t_hoe    = load_tag_recursive(zf, "mineable/hoe")
        t_stone  = load_tag_recursive(zf, "needs_stone_tool")
        t_iron   = load_tag_recursive(zf, "needs_iron_tool")
        t_diam   = load_tag_recursive(zf, "needs_diamond_tool")

        resolver = ModelResolver(zf)

        bs_files = sorted(
            n for n in zf.namelist()
            if n.startswith("assets/minecraft/blockstates/") and n.endswith(".json")
        )

        # Texture registry (indices 0..14 reserved)
        tex_to_id = {p: i for i, p in enumerate(RESERVED_TEX_PATHS)}
        tex_list = list(RESERVED_TEX_PATHS)

        def reg_tex(tex_rel: str) -> int:
            path = f"textures/{tex_rel}.png"
            if path not in tex_to_id:
                tex_to_id[path] = len(tex_list)
                tex_list.append(path)
            return tex_to_id[path]

        # Block records: list of dicts; IDs 0..5 reserved
        blocks = []
        name_to_id = {}

        # Populate reserved 0..5 first
        for rname in RESERVED_BLOCKS:
            name_to_id[rname] = len(blocks)
            blocks.append({"name": rname, "reserved": True})

        skipped = 0
        for bs_path in bs_files:
            blk_name = os.path.basename(bs_path)[:-5]
            if blk_name in EXCLUDE_EXACT or blk_name.endswith(EXCLUDE_SUFFIXES):
                skipped += 1
                continue

            bs = read_json(zf, bs_path)
            if not bs or "variants" not in bs:
                skipped += 1
                continue

            variants = bs["variants"]
            # Detect axis-rotatable pillar/log blocks
            has_axis = ("axis=y" in variants and "axis=x" in variants and "axis=z" in variants)
            v_key = "axis=y" if has_axis else ("" if "" in variants else next(iter(variants.keys())))
            v_entry = variants[v_key]
            if isinstance(v_entry, list):
                v_entry = v_entry[0]
            model_name = v_entry.get("model")
            if not model_name:
                skipped += 1
                continue

            resolved = resolver.resolve(model_name)
            if not is_full_cube_model(resolved):
                skipped += 1
                continue

            faces_rel, tint_mask = extract_6_faces(resolver, resolved)
            if not faces_rel:
                skipped += 1
                continue

            face_ids_y = [reg_tex(f) for f in faces_rel]

            tool_mask = 0
            if blk_name in t_pick:   tool_mask |= TOOL_PICKAXE
            if blk_name in t_axe:    tool_mask |= TOOL_AXE
            if blk_name in t_shovel: tool_mask |= TOOL_SHOVEL
            if blk_name in t_hoe:    tool_mask |= TOOL_HOE

            min_tier = 0
            req_tool = False
            if blk_name in t_diam:
                min_tier = 4; req_tool = True
            elif blk_name in t_iron:
                min_tier = 3; req_tool = True
            elif blk_name in t_stone:
                min_tier = 2; req_tool = True
            elif tool_mask & TOOL_PICKAXE:
                min_tier = 1; req_tool = True

            h, br, fric, rough, snd, metallic = classify_material(blk_name, tool_mask)
            drop_name, dmin, dmax = parse_loot_drop(zf, blk_name)

            flags = F_SOLID | F_OPAQUE | F_SHADOW_OPAQUE
            if req_tool:   flags |= F_REQUIRES_TOOL
            if metallic:   flags |= F_METALLIC
            if tint_mask:  flags |= F_TINT_BIOME

            rec = {
                "name": blk_name,
                "reserved": False,
                "tex_faces": face_ids_y,
                "hardness": h,
                "blast_res": br,
                "drop_name": drop_name,
                "drop_min": dmin,
                "drop_max": dmax,
                "tool_mask": tool_mask,
                "min_tier": min_tier,
                "friction": fric,
                "roughness": rough,
                "tint_mask": tint_mask,
                "sound": snd,
                "orient": ORIENT_AXIS if has_axis else ORIENT_NONE,
                "flags": flags,
                "next_state": 0,
                "prev_state": 0,
            }

            if blk_name in name_to_id:
                # Enrich reserved block (dirt/cobblestone/stone) with parsed properties
                bid = name_to_id[blk_name]
                rec["base_id"] = bid
                blocks[bid] = rec
            else:
                bid = len(blocks)
                name_to_id[blk_name] = bid
                rec["base_id"] = bid
                blocks.append(rec)

                if has_axis:
                    for ax in ("x", "z"):
                        ax_rec = dict(rec)
                        ax_rec["name"] = f"{blk_name}[axis={ax}]"
                        ax_rec["tex_faces"] = [reg_tex(f) for f in rotate_faces_axis(faces_rel, ax)]
                        ax_rec["base_id"] = bid
                        blocks.append(ax_rec)

        # Resolve drop_item_id, copper oxidation (next_state_id), and axe stripping (prev_state_id)
        ox_chains = [
            ("copper_block", "exposed_copper", "weathered_copper", "oxidized_copper"),
            ("cut_copper", "exposed_cut_copper", "weathered_cut_copper", "oxidized_cut_copper"),
            ("chiseled_copper", "exposed_chiseled_copper", "weathered_chiseled_copper", "oxidized_chiseled_copper"),
        ]
        for chain in ox_chains:
            for a, b in zip(chain, chain[1:]):
                if a in name_to_id and b in name_to_id:
                    ia, ib = name_to_id[a], name_to_id[b]
                    blocks[ia]["next_state"] = ib
                    blocks[ia]["flags"] |= F_OXIDIZES
                    blocks[ib]["prev_state"] = ia

        for b in blocks:
            if b.get("reserved"):
                continue
            dname = b.get("drop_name")
            b["drop_id"] = name_to_id.get(dname, b["base_id"]) if dname else 0
            # Stripped log link (oak_log -> stripped_oak_log via prev_state_id)
            if not b["name"].startswith("stripped_") and "[" not in b["name"]:
                sname = "stripped_" + b["name"]
                if sname in name_to_id:
                    b["prev_state"] = name_to_id[sname]

    # Emit C11 header
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    lines = [
        "#ifndef VF_PANTRY_CUBES_H",
        "#define VF_PANTRY_CUBES_H",
        "",
        "/* AUTO-GENERATED by parse_pantry_cubes.py from local client.jar.",
        " * Contains ONLY Minecraft resource path strings + flat 48B vf_block_def_t.",
        " * Zero Mojang binary assets are embedded. */",
        "",
        '#include "vf_stone_world.h"',
        "",
        f"#define VF_PANTRY_TEX_COUNT  {len(tex_list)}u",
        f"#define VF_PANTRY_CUBE_COUNT {len(blocks)}u",
        "",
        "static const char *const VF_PANTRY_TEX_PATHS[VF_PANTRY_TEX_COUNT] = {",
    ]
    for tp in tex_list:
        lines.append(f'    "{tp}",')
    lines.append("};")
    lines.append("")
    lines.append("static const char *const VF_PANTRY_BLOCK_NAMES[VF_PANTRY_CUBE_COUNT] = {")
    for b in blocks:
        lines.append(f'    "{b["name"]}",')
    lines.append("};")
    lines.append("")
    lines.append("static const vf_block_def_t VF_PANTRY_CUBE_DEFS[VF_PANTRY_CUBE_COUNT] = {")
    for idx, b in enumerate(blocks):
        if b.get("reserved"):
            lines.append(f"    /* {idx:4d} {b['name']} (reserved core slot) */ {{ {{0}}, 0, 0, 0, 0, 0, {idx}u, 0, 0, 0, 0, {{0,0,0}}, 0, 166u, 220u, 0, 0, 0, 0, 0, 0u, 0u }},")
        else:
            tf = b["tex_faces"]
            lines.append(
                f"    /* {idx:4d} {b['name']} */ {{ "
                f"{{{tf[0]}u,{tf[1]}u,{tf[2]}u,{tf[3]}u,{tf[4]}u,{tf[5]}u}}, "
                f"{b['hardness']}u, {b['blast_res']}u, {b['drop_id']}u, "
                f"{b['next_state']}u, {b['prev_state']}u, {b['base_id']}u, "
                f"{b['tool_mask']}u, {b['min_tier']}u, {b['drop_min']}u, {b['drop_max']}u, "
                f"{{0u,0u,0u}}, 0u, {b['friction']}u, {b['roughness']}u, "
                f"{b['tint_mask']}u, {b['sound']}u, {b['orient']}u, VF_CAT_CUBE, 0u, "
                f"{b['flags']}u, 0u }},"
            )
    lines.append("};")
    lines.append("")
    lines.append("#endif /* VF_PANTRY_CUBES_H */")

    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

    print(f"[VoxelFlow][Pantry] Parsed {jar_path}")
    print(f"  CUBE states generated : {len(blocks)} (skipped non-cube: {skipped})")
    print(f"  Unique texture paths  : {len(tex_list)} (0..14 core + {len(tex_list) - len(RESERVED_TEX_PATHS)} pantry)")
    print(f"  Output header         : {out_path} ({os.path.getsize(out_path)} bytes)")


if __name__ == "__main__":
    main()
