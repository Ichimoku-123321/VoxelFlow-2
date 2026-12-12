#include "vf_cmd.h"
#include "vf_app_internal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * VoxelFlow 8D-2 — Headless Command Line / Palette / Token Parser
 *  - Split from vf_cmd_io.c so both files stay comfortably <= 350 lines
 * ============================================================================ */

static uint16_t g_pal_blk[256];
static uint8_t  g_pal_meta[256];
static uint8_t  g_pal_set[256];

void vf_cmd_reset_palette(void) {
    memset(g_pal_set, 0, sizeof(g_pal_set));
}

static uint32_t f32_to_u32(float v) {
    uint32_t u = 0u;
    memcpy(&u, &v, sizeof(u));
    return u;
}

static int parse_i32(const char *s, int32_t *out) {
    if (!s || !*s) return 0;
    char *end = NULL;
    long v = strtol(s, &end, 0);
    if (end == s || *end != '\0') return 0;
    *out = (int32_t)v;
    return 1;
}

static int parse_f32(const char *s, float *out) {
    if (!s || !*s) return 0;
    char *end = NULL;
    float v = strtof(s, &end);
    if (end == s || *end != '\0') return 0;
    *out = v;
    return 1;
}

static int cmd_resolve_block(const char *tok, uint16_t *out_blk, uint8_t *out_meta) {
    if (!tok || !*tok) return 0;
    char name[96];
    uint8_t meta = 0u;
    const char *colon = strchr(tok, ':');
    if (colon) {
        size_t nlen = (size_t)(colon - tok);
        if (nlen == 0u || nlen >= sizeof(name)) return 0;
        memcpy(name, tok, nlen);
        name[nlen] = '\0';
        int32_t mv = 0;
        if (!parse_i32(colon + 1, &mv)) return 0;
        meta = (uint8_t)(mv & 15);
    } else {
        size_t nlen = strlen(tok);
        if (nlen >= sizeof(name)) return 0;
        memcpy(name, tok, nlen + 1u);
    }

    if (out_meta) *out_meta = meta;
    if (name[0] >= '0' && name[0] <= '9') {
        int32_t id = 0;
        if (!parse_i32(name, &id) || id < 0 || id > 4095) return 0;
        *out_blk = (uint16_t)id;
        return 1;
    }
    if (name[1] == '\0') {
        if (g_pal_set[(uint8_t)name[0]]) {
            *out_blk = g_pal_blk[(uint8_t)name[0]];
            if (out_meta && !colon) *out_meta = g_pal_meta[(uint8_t)name[0]];
            return 1;
        }
        switch (name[0]) {
            case 's': *out_blk = VF_ST_STONE; return 1;
            case 'c': *out_blk = VF_ST_COBBLE; return 1;
            case 'a': case '.': case '_': *out_blk = VF_ST_AIR; return 1;
            case 'b': *out_blk = find_blk_by_name("redstone_bus"); return (*out_blk != VF_ST_AIR);
            case 'l': *out_blk = find_blk_by_name("lever"); return (*out_blk != VF_ST_AIR);
            case 'r': *out_blk = find_blk_by_name("redstone_wire"); return (*out_blk != VF_ST_AIR);
            default: break;
        }
    }
    if (strcmp(name, "air") == 0) { *out_blk = VF_ST_AIR; return 1; }
    if (strcmp(name, "stone") == 0) { *out_blk = VF_ST_STONE; return 1; }
    if (strcmp(name, "dirt") == 0) { *out_blk = VF_ST_DIRT; return 1; }
    if (strcmp(name, "cobblestone") == 0 || strcmp(name, "cobble") == 0) {
        *out_blk = VF_ST_COBBLE; return 1;
    }
    uint16_t id = find_blk_by_name(name);
    if (id != VF_ST_AIR) { *out_blk = id; return 1; }
    return 0;
}

static int cmd_exec_map(int32_t y, int32_t x0, int32_t z0, const char *grid) {
    int32_t col = 0, row = 0;
    for (size_t i = 0u; grid[i] != '\0'; ) {
        char ch = grid[i];
        if (ch == '/') { row++; col = 0; i++; continue; }
        if (ch == '.') { col++; i++; continue; }
        size_t j = i + 1u;
        while (grid[j] == ch) j++;
        int32_t run = (int32_t)(j - i);
        uint16_t bid = VF_ST_AIR;
        uint8_t  meta = 0u;
        if (ch == '_') {
            bid = VF_ST_AIR;
        } else if (g_pal_set[(uint8_t)ch]) {
            bid  = g_pal_blk[(uint8_t)ch];
            meta = g_pal_meta[(uint8_t)ch];
        } else {
            char one[2] = { ch, '\0' };
            if (!cmd_resolve_block(one, &bid, &meta)) {
                vf_cmd_outf("[FAIL] map: unknown palette char '%c'\n", ch);
                return -1;
            }
        }
        vf_cmd_t c;
        memset(&c, 0, sizeof(c));
        c.op = (run > 1) ? VF_CMD_BOX : VF_CMD_SET;
        c.meta = meta; c.blk_id = bid;
        c.x0 = x0 + col; c.y0 = y; c.z0 = z0 + row;
        c.x1 = x0 + col + run - 1; c.y1 = y; c.z1 = z0 + row;
        if (vf_cmd_push_raw(&c) != 0) return -1;
        col += run;
        i = j;
    }
    return 0;
}

int vf_cmd_parse_line_depth(const char *line, int depth) {
    if (!line) return 0;
    char buf[1024];
    size_t len = 0u;
    while (line[len] && line[len] != '\r' && line[len] != '\n' && len + 1u < sizeof(buf)) {
        buf[len] = line[len];
        len++;
    }
    buf[len] = '\0';

    char *tok[32];
    int ntok = 0;
    char *p = buf;
    while (*p && ntok < 32) {
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p || *p == '#' || (p[0] == '/' && p[1] == '/')) break;
        tok[ntok++] = p;
        while (*p && !isspace((unsigned char)*p)) p++;
        if (*p) *p++ = '\0';
    }
    if (ntok == 0) return 0;

    const char *op = tok[0];
    vf_cmd_t c;
    memset(&c, 0, sizeof(c));

    if (strcmp(op, "pal") == 0) {
        for (int i = 1; i < ntok; ++i) {
            char *eq = strchr(tok[i], '=');
            if (!eq || eq == tok[i] || eq[1] == '\0') return -1;
            uint8_t key = (uint8_t)tok[i][0];
            uint16_t bid = 0u; uint8_t meta = 0u;
            if (!cmd_resolve_block(eq + 1, &bid, &meta)) {
                vf_cmd_outf("[FAIL] pal: unknown block '%s'\n", eq + 1);
                return -1;
            }
            g_pal_blk[key] = bid; g_pal_meta[key] = meta; g_pal_set[key] = 1u;
        }
        return 0;
    }
    if (strcmp(op, "map") == 0 && ntok >= 5) {
        int32_t y = 0, x0 = 0, z0 = 0;
        if (!parse_i32(tok[1], &y) || !parse_i32(tok[2], &x0) || !parse_i32(tok[3], &z0)) return -1;
        return cmd_exec_map(y, x0, z0, tok[4]);
    }
    if (strcmp(op, "run") == 0 && ntok >= 2) {
        return vf_cmd_exec_file_depth(tok[1], depth);
    }
    if (strcmp(op, "set") == 0 && ntok >= 5) {
        c.op = VF_CMD_SET;
        if (!parse_i32(tok[1], &c.x0) || !parse_i32(tok[2], &c.y0) || !parse_i32(tok[3], &c.z0)) return -1;
        if (!cmd_resolve_block(tok[4], &c.blk_id, &c.meta)) return -1;
        return vf_cmd_push_raw(&c);
    }
    if ((strcmp(op, "box") == 0 || strcmp(op, "boxh") == 0 || strcmp(op, "line") == 0) && ntok >= 8) {
        c.op = (op[0] == 'l') ? VF_CMD_LINE : ((op[3] == 'h') ? VF_CMD_BOXH : VF_CMD_BOX);
        if (!parse_i32(tok[1], &c.x0) || !parse_i32(tok[2], &c.y0) || !parse_i32(tok[3], &c.z0) ||
            !parse_i32(tok[4], &c.x1) || !parse_i32(tok[5], &c.y1) || !parse_i32(tok[6], &c.z1)) return -1;
        if (!cmd_resolve_block(tok[7], &c.blk_id, &c.meta)) return -1;
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "clear") == 0 && ntok >= 7) {
        c.op = VF_CMD_CLEAR;
        if (!parse_i32(tok[1], &c.x0) || !parse_i32(tok[2], &c.y0) || !parse_i32(tok[3], &c.z0) ||
            !parse_i32(tok[4], &c.x1) || !parse_i32(tok[5], &c.y1) || !parse_i32(tok[6], &c.z1)) return -1;
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "ring") == 0 && ntok >= 6) {
        c.op = VF_CMD_RING;
        if (!parse_i32(tok[1], &c.x0) || !parse_i32(tok[2], &c.y0) || !parse_i32(tok[3], &c.z0) ||
            !parse_i32(tok[4], &c.x1)) return -1;
        if (ntok >= 7 && parse_i32(tok[5], &c.y1)) {
            if (!cmd_resolve_block(tok[6], &c.blk_id, &c.meta)) return -1;
        } else {
            c.y1 = 1;
            if (!cmd_resolve_block(tok[5], &c.blk_id, &c.meta)) return -1;
        }
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "tp") == 0 && ntok >= 4) {
        float fx = 0.0f, fy = 0.0f, fz = 0.0f;
        if (!parse_f32(tok[1], &fx) || !parse_f32(tok[2], &fy) || !parse_f32(tok[3], &fz)) return -1;
        c.op = VF_CMD_TP;
        c.x0 = (int32_t)f32_to_u32(fx); c.y0 = (int32_t)f32_to_u32(fy); c.z0 = (int32_t)f32_to_u32(fz);
        if (ntok >= 6) {
            float yaw = 0.0f, pitch = 0.0f;
            if (parse_f32(tok[4], &yaw) && parse_f32(tok[5], &pitch)) {
                c.meta = 1u; c.x1 = (int32_t)f32_to_u32(yaw); c.y1 = (int32_t)f32_to_u32(pitch);
            }
        }
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "time") == 0 && ntok >= 2) {
        float u = 0.0f;
        if (!parse_f32(tok[1], &u)) return -1;
        c.op = VF_CMD_TIME; c.aux = f32_to_u32(u);
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "mode") == 0 && ntok >= 2) {
        c.op = VF_CMD_MODE;
        if (strcmp(tok[1], "creative") == 0 || strcmp(tok[1], "1") == 0) c.meta = 1u;
        else if (strcmp(tok[1], "fly") == 0) c.meta = 2u;
        else if (strcmp(tok[1], "walk") == 0) c.meta = 3u;
        else c.meta = 0u;
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "rs") == 0 && ntok >= 5) {
        int32_t prm = 0;
        c.op = VF_CMD_RS;
        if (!parse_i32(tok[1], &c.x0) || !parse_i32(tok[2], &c.y0) || !parse_i32(tok[3], &c.z0) ||
            !parse_i32(tok[4], &prm)) return -1;
        c.blk_id = (uint16_t)(prm & 0xFF);
        if (ntok >= 6 && parse_i32(tok[5], &c.x1)) c.meta |= 1u;
        if (ntok >= 7 && parse_i32(tok[6], &c.y1)) c.meta |= 2u;
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "drum") == 0 && ntok >= 5) {
        int32_t pre = 0;
        c.op = VF_CMD_DRUM;
        if (!parse_i32(tok[1], &c.x0) || !parse_i32(tok[2], &c.y0) || !parse_i32(tok[3], &c.z0) ||
            !parse_i32(tok[4], &pre)) return -1;
        c.blk_id = (uint16_t)pre;
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "drum_op") == 0 && ntok >= 6) {
        int32_t row = 0; char *end = NULL;
        c.op = VF_CMD_DRUM_OP;
        if (!parse_i32(tok[1], &c.x0) || !parse_i32(tok[2], &c.y0) || !parse_i32(tok[3], &c.z0) ||
            !parse_i32(tok[4], &row)) return -1;
        unsigned long hx = strtoul(tok[5], &end, 16);
        if (end == tok[5]) return -1;
        c.blk_id = (uint16_t)(row & 63); c.aux = (uint32_t)(hx & 0xFFFFu);
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "tick") == 0 && ntok >= 2) {
        int32_t n = 1;
        if (!parse_i32(tok[1], &n) || n < 0) return -1;
        c.op = VF_CMD_TICK; c.aux = (uint32_t)n;
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "assert_sig") == 0 && ntok >= 5) {
        int32_t val = 0;
        c.op = VF_CMD_ASSERT_SIG;
        if (!parse_i32(tok[1], &c.x0) || !parse_i32(tok[2], &c.y0) || !parse_i32(tok[3], &c.z0) ||
            !parse_i32(tok[4], &val)) return -1;
        c.aux = (uint32_t)(val & 0xFF);
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "assert_blk") == 0 && ntok >= 5) {
        c.op = VF_CMD_ASSERT_BLK;
        if (!parse_i32(tok[1], &c.x0) || !parse_i32(tok[2], &c.y0) || !parse_i32(tok[3], &c.z0)) return -1;
        if (!cmd_resolve_block(tok[4], &c.blk_id, &c.meta)) return -1;
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "body_detach") == 0 && ntok >= 4) {
        c.op = VF_CMD_BODY_DETACH;
        if (!parse_i32(tok[1], &c.x0) || !parse_i32(tok[2], &c.y0) || !parse_i32(tok[3], &c.z0)) return -1;
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "body_drydock") == 0 && ntok >= 3) {
        int32_t bid = 0, on = 0;
        if (!parse_i32(tok[1], &bid) || !parse_i32(tok[2], &on)) return -1;
        c.op = VF_CMD_BODY_DRYDOCK; c.blk_id = (uint16_t)bid; c.meta = (uint8_t)(on ? 1u : 0u);
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "body_rot") == 0 && ntok >= 5) {
        int32_t bid = 0; float yaw = 0.0f, pit = 0.0f, rol = 0.0f;
        if (!parse_i32(tok[1], &bid) || !parse_f32(tok[2], &yaw) ||
            !parse_f32(tok[3], &pit) || !parse_f32(tok[4], &rol)) return -1;
        c.op = VF_CMD_BODY_ROT; c.blk_id = (uint16_t)bid;
        c.x0 = (int32_t)f32_to_u32(yaw); c.y0 = (int32_t)f32_to_u32(pit); c.z0 = (int32_t)f32_to_u32(rol);
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "body_set") == 0 && ntok >= 6) {
        int32_t bid = 0, mv = 0;
        if (!parse_i32(tok[1], &bid) || !parse_i32(tok[2], &c.x0) ||
            !parse_i32(tok[3], &c.y0) || !parse_i32(tok[4], &c.z0)) return -1;
        if (!cmd_resolve_block(tok[5], &c.blk_id, &c.meta)) return -1;
        if (ntok >= 7 && parse_i32(tok[6], &mv)) c.meta = (uint8_t)(mv & 15);
        c.op = VF_CMD_BODY_SET; c.aux = (uint32_t)bid;
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "assert_body") == 0 && ntok >= 4) {
        int32_t bid = 0, exp = 0;
        if (!parse_i32(tok[1], &bid) || !parse_i32(tok[3], &exp)) return -1;
        c.op = VF_CMD_ASSERT_BODY; c.blk_id = (uint16_t)bid; c.aux = (uint32_t)exp;
        if (strcmp(tok[2], "active") == 0) c.meta = 0u;
        else if (strcmp(tok[2], "blocks") == 0) c.meta = 1u;
        else if (strcmp(tok[2], "angle") == 0) c.meta = 2u;
        else return -1;
        return vf_cmd_push_raw(&c);
    }
    if (strcmp(op, "helm") == 0 && ntok >= 12) {
        int32_t b = 0, bid = 0; uint32_t mask = 0u;
        if (!parse_i32(tok[1], &c.x0) || !parse_i32(tok[2], &c.y0) || !parse_i32(tok[3], &c.z0)) return -1;
        for (int i = 0; i < 8; ++i) { if (!parse_i32(tok[4 + i], &b)) return -1; if (b) mask |= (1u << i); }
        if (ntok >= 13 && parse_i32(tok[12], &bid)) { c.meta = 1u; c.blk_id = (uint16_t)bid; }
        c.op = VF_CMD_HELM; c.aux = mask;
        return vf_cmd_push_raw(&c);
    }
    vf_cmd_outf("[FAIL] unknown command: %s\n", op);
    return -1;
}
