#define _POSIX_C_SOURCE 200809L
#include "vf_physics_internal.h"
#include "vf_subspace.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

vf_body_pool_t g_bodies;

void vf_body_init(void) {
    memset(&g_bodies, 0, sizeof(g_bodies));
    for (uint32_t i = 0u; i < VF_BODY_MAX; ++i) {
        vf_quat_identity(g_bodies.quat[i]);
        vf_quat_identity(g_bodies.prev_quat[i]);
        g_bodies.rs_node_id[i] = VF_RS_NONE;
    }
    g_bodies.used[0] = 1u; /* Slot 0 = static world */
}

uint16_t vf_body_alloc(void) {
    for (uint16_t i = 1u; i < VF_BODY_MAX; ++i) {
        if (!g_bodies.used[i]) {
            g_bodies.used[i] = 1u; g_bodies.flags[i] = 0u;
            g_bodies.parent_id[i] = 0u; g_bodies.depth[i] = 0u; g_bodies.block_count[i] = 0u;
            memset(g_bodies.pos[i], 0, 12u); memset(g_bodies.prev_pos[i], 0, 12u);
            vf_quat_identity(g_bodies.quat[i]); vf_quat_identity(g_bodies.prev_quat[i]);
            memset(g_bodies.vel[i], 0, 12u); memset(g_bodies.ang_vel[i], 0, 12u); memset(g_bodies.com[i], 0, 12u);
            g_bodies.mass[i] = 1.0f; g_bodies.inv_mass[i] = 1.0f;
            g_bodies.inv_inertia[i][0] = g_bodies.inv_inertia[i][1] = g_bodies.inv_inertia[i][2] = 1.0f;
            memset(g_bodies.min_b[i], 0, 12u); memset(g_bodies.max_b[i], 0, 12u);
            g_bodies.joint_axis[i] = 4u; g_bodies.joint_mode[i] = VF_HINGE_MODE_SERVO;
            memset(g_bodies.pivot_parent[i], 0, 12u); memset(g_bodies.pivot_child[i], 0, 12u);
            g_bodies.joint_angle[i] = 0.0f; g_bodies.joint_target[i] = 0.0f;
            g_bodies.rs_node_id[i] = VF_RS_NONE;
            return i;
        }
    }
    return 0u;
}

void vf_body_free(uint16_t bid) {
    if (bid == 0u || bid >= VF_BODY_MAX) return;
    g_bodies.used[bid]  = 0u;
    g_bodies.flags[bid] = 0u;
    g_bodies.rs_node_id[bid] = VF_RS_NONE;
}

int vf_body_is_natural_ground(uint16_t blk_id) {
    uint16_t id = VF_CELL_ID(blk_id);
    if (id == VF_ST_AIR || id == VF_ST_DIRT || id == VF_ST_STONE || id == VF_ST_SAND) return 1;
    if (g_obsidian_blk_id > 0u && id == g_obsidian_blk_id) return 1;
    const char *nm = vf_stone_get_block_name(id);
    if (!nm || !nm[0]) return 1;
    if (strcmp(nm, "air") == 0 || strcmp(nm, "dirt") == 0 || strcmp(nm, "stone") == 0 ||
        strcmp(nm, "sand") == 0 || strcmp(nm, "gravel") == 0 || strcmp(nm, "grass_block") == 0 ||
        strcmp(nm, "obsidian") == 0 || strcmp(nm, "bedrock") == 0 ||
        strcmp(nm, "deepslate") == 0 || strcmp(nm, "netherrack") == 0) {
        return 1;
    }
    size_t len = strlen(nm);
    if (len >= 4u && strcmp(nm + len - 4u, "_ore") == 0) return 1;
    return 0;
}

static void body_recompute_inertia(uint16_t bid) {
    float m = (g_bodies.mass[bid] > 1e-3f) ? g_bodies.mass[bid] : 1.0f;
    g_bodies.inv_mass[bid] = 1.0f / m;
    float sx = (float)(g_bodies.max_b[bid][0] - g_bodies.min_b[bid][0] + 1);
    float sy = (float)(g_bodies.max_b[bid][1] - g_bodies.min_b[bid][1] + 1);
    float sz = (float)(g_bodies.max_b[bid][2] - g_bodies.min_b[bid][2] + 1);
    float ix = (1.0f / 12.0f) * m * (sy * sy + sz * sz);
    float iy = (1.0f / 12.0f) * m * (sx * sx + sz * sz);
    float iz = (1.0f / 12.0f) * m * (sx * sx + sy * sy);
    g_bodies.inv_inertia[bid][0] = (ix > 1e-3f) ? (1.0f / ix) : 1.0f;
    g_bodies.inv_inertia[bid][1] = (iy > 1e-3f) ? (1.0f / iy) : 1.0f;
    g_bodies.inv_inertia[bid][2] = (iz > 1e-3f) ? (1.0f / iz) : 1.0f;
}

void vf_body_recompute_bounds(uint16_t bid, int32_t lx, int32_t ly, int32_t lz,
                              uint16_t old_blk, uint16_t new_blk) {
    if (bid == 0u || bid >= VF_BODY_MAX || !g_bodies.used[bid]) return;
    int was_air = (VF_CELL_ID(old_blk) == VF_ST_AIR);
    int is_air  = (VF_CELL_ID(new_blk) == VF_ST_AIR);
    if (was_air && !is_air) {
        if (g_bodies.block_count[bid] == 0u) {
            g_bodies.min_b[bid][0] = g_bodies.max_b[bid][0] = lx;
            g_bodies.min_b[bid][1] = g_bodies.max_b[bid][1] = ly;
            g_bodies.min_b[bid][2] = g_bodies.max_b[bid][2] = lz;
        } else {
            if (lx < g_bodies.min_b[bid][0]) g_bodies.min_b[bid][0] = lx;
            if (ly < g_bodies.min_b[bid][1]) g_bodies.min_b[bid][1] = ly;
            if (lz < g_bodies.min_b[bid][2]) g_bodies.min_b[bid][2] = lz;
            if (lx > g_bodies.max_b[bid][0]) g_bodies.max_b[bid][0] = lx;
            if (ly > g_bodies.max_b[bid][1]) g_bodies.max_b[bid][1] = ly;
            if (lz > g_bodies.max_b[bid][2]) g_bodies.max_b[bid][2] = lz;
        }
        g_bodies.block_count[bid]++;
        g_bodies.mass[bid] = (float)g_bodies.block_count[bid] * 100.0f;
        body_recompute_inertia(bid);
    } else if (!was_air && is_air && g_bodies.block_count[bid] > 0u) {
        g_bodies.block_count[bid]--;
        g_bodies.mass[bid] = (g_bodies.block_count[bid] > 0u) ? ((float)g_bodies.block_count[bid] * 100.0f) : 1.0f;
        body_recompute_inertia(bid);
    }
}

/* Open-addressed BFS visited set (zero heap alloc, 16384 slots) */
#define VF_BFS_HASH_CAP  16384u
#define VF_BFS_HASH_MASK (VF_BFS_HASH_CAP - 1u)

typedef struct vf_bfs_node { int32_t x, y, z; uint16_t cell; } vf_bfs_node_t;

static uint64_t      s_bfs_keys[VF_BFS_HASH_CAP];
static uint8_t       s_bfs_used[VF_BFS_HASH_CAP];
static vf_bfs_node_t s_bfs_q[VF_BODY_MAX_BFS_BLOCKS];

static int bfs_try_mark(int32_t x, int32_t y, int32_t z) {
    uint64_t k = pack_blk_key(x, y, z);
    uint32_t h = (uint32_t)((k ^ (k >> 33)) * 0xff51afd7ed558ccdULL) & VF_BFS_HASH_MASK;
    for (uint32_t p = 0u; p < VF_BFS_HASH_CAP; ++p) {
        uint32_t idx = (h + p) & VF_BFS_HASH_MASK;
        if (!s_bfs_used[idx]) {
            s_bfs_used[idx] = 1u;
            s_bfs_keys[idx] = k;
            return 1;
        }
        if (s_bfs_keys[idx] == k) return 0;
    }
    return 0;
}

uint16_t vf_body_detach_from_anchor(int32_t ax, int32_t ay, int32_t az) {
    uint16_t acell = get_block_world(ax, ay, az);
    if (rs_kind_for_block(VF_CELL_ID(acell)) != VF_RS_KIND_ANCHOR) return 0u;

    uint16_t bid = vf_body_alloc();
    if (bid == 0u) return 0u;

    memset(s_bfs_used, 0, sizeof(s_bfs_used));
    uint32_t qh = 0u, qt = 0u;
    bfs_try_mark(ax, ay, az);
    s_bfs_q[qt++] = (vf_bfs_node_t){ ax, ay, az, acell };

    static const int8_t D6[6][3] = {
        { 1,0,0 }, { -1,0,0 }, { 0,1,0 }, { 0,-1,0 }, { 0,0,1 }, { 0,0,-1 }
    };
    while (qh < qt) {
        vf_bfs_node_t cur = s_bfs_q[qh++];
        for (int d = 0; d < 6 && qt < VF_BODY_MAX_BFS_BLOCKS; ++d) {
            int32_t nx = cur.x + D6[d][0];
            int32_t ny = cur.y + D6[d][1];
            int32_t nz = cur.z + D6[d][2];
            uint16_t nc = get_block_world(nx, ny, nz);
            if (vf_body_is_natural_ground(nc)) continue;
            if (bfs_try_mark(nx, ny, nz)) {
                s_bfs_q[qt++] = (vf_bfs_node_t){ nx, ny, nz, nc };
            }
        }
    }

    g_bodies.pos[bid][0] = g_bodies.prev_pos[bid][0] = (float)ax;
    g_bodies.pos[bid][1] = g_bodies.prev_pos[bid][1] = (float)ay;
    g_bodies.pos[bid][2] = g_bodies.prev_pos[bid][2] = (float)az;
    vf_quat_identity(g_bodies.quat[bid]); vf_quat_identity(g_bodies.prev_quat[bid]);
    g_bodies.flags[bid] = (uint8_t)(VF_BODY_F_ACTIVE | VF_BODY_F_DRYDOCK);

    double sum_x = 0.0, sum_y = 0.0, sum_z = 0.0;
    double total_mass = 0.0;
    int32_t mn[3] = { 0, 0, 0 }, mx[3] = { 0, 0, 0 };

    /* Pass 1: snapshot RS parameters & remove from world (body_id=0) */
    static uint8_t  s_rs_param[VF_BODY_MAX_BFS_BLOCKS];
    static uint8_t  s_rs_cmask[VF_BODY_MAX_BFS_BLOCKS];
    static uint8_t  s_rs_mir[VF_BODY_MAX_BFS_BLOCKS];
    static uint8_t  s_rs_card[VF_BODY_MAX_BFS_BLOCKS];
    for (uint32_t i = 0u; i < qt; ++i) {
        s_rs_param[i] = 0u; s_rs_cmask[i] = 0x3Fu; s_rs_mir[i] = 0u; s_rs_card[i] = 0u;
        uint16_t old_rs = vf_rs_find(&g_rs, 0u, s_bfs_q[i].x, s_bfs_q[i].y, s_bfs_q[i].z);
        if (old_rs != VF_RS_NONE) {
            s_rs_param[i] = g_rs.param[old_rs];
            s_rs_cmask[i] = g_rs.conn_mask[old_rs];
            s_rs_mir[i]   = g_rs.mirror[old_rs];
            if (g_rs.kind[old_rs] == VF_RS_KIND_DRUM) {
                uint8_t d = g_rs.drum_id[old_rs];
                if (d < VF_BB_MAX_DRUMS && g_bb_drums.used[d]) {
                    s_rs_card[i] = g_bb_drums.card_id[d];
                    g_bb_drums.card_id[d] = 0u; /* detach card so rs_sync doesn't free it */
                }
            }
        }
        /* Relocate container hash entry & SoA coords to body-local if present */
        uint64_t ock = pack_blk_key(s_bfs_q[i].x, s_bfs_q[i].y, s_bfs_q[i].z);
        uint16_t cid = vf_cont_hash_find(&g_cont, ock);
        if (cid != VF_CONT_NONE && cid < VF_CONT_MAX) {
            int32_t lx = s_bfs_q[i].x - ax, ly = s_bfs_q[i].y - ay, lz = s_bfs_q[i].z - az;
            vf_cont_hash_remove(&g_cont, ock);
            g_cont.wx[cid] = lx; g_cont.wy[cid] = ly; g_cont.wz[cid] = lz;
            uint64_t nck = pack_blk_key(lx, ly, lz) ^ ((uint64_t)bid * 0x9e3779b97f4a7c15ULL);
            vf_cont_hash_insert(&g_cont, nck, cid);
        }
        set_block_world(s_bfs_q[i].x, s_bfs_q[i].y, s_bfs_q[i].z, VF_ST_AIR);
    }

    /* Pass 2: place into body-local grid (anchor at 0,0,0) */
    for (uint32_t i = 0u; i < qt; ++i) {
        int32_t lx = s_bfs_q[i].x - ax;
        int32_t ly = s_bfs_q[i].y - ay;
        int32_t lz = s_bfs_q[i].z - az;
        int32_t lc[3] = { lx, ly, lz };
        for (int k = 0; k < 3; ++k) {
            if (lc[k] < mn[k]) mn[k] = lc[k];
            if (lc[k] > mx[k]) mx[k] = lc[k];
        }

        set_block_body(bid, lx, ly, lz, s_bfs_q[i].cell);

        uint16_t new_rs = vf_rs_find(&g_rs, bid, lx, ly, lz);
        if (new_rs != VF_RS_NONE) {
            g_rs.param[new_rs]     = s_rs_param[i];
            g_rs.conn_mask[new_rs] = s_rs_cmask[i];
            g_rs.mirror[new_rs]    = s_rs_mir[i];
            if (g_rs.kind[new_rs] == VF_RS_KIND_DRUM && s_rs_card[i] > 0u) {
                uint8_t d = g_rs.drum_id[new_rs];
                if (d < VF_BB_MAX_DRUMS && g_bb_drums.used[d]) {
                    if (g_bb_drums.card_id[d] > 0u) vf_bb_card_free(&g_bb_cards, g_bb_drums.card_id[d]);
                    g_bb_drums.card_id[d] = s_rs_card[i];
                    vf_bb_drum_reset(&g_bb_drums, d);
                }
            }
            if (lx == 0 && ly == 0 && lz == 0 && g_rs.kind[new_rs] == VF_RS_KIND_ANCHOR) {
                g_bodies.rs_node_id[bid] = new_rs;
            }
        }
        sum_x += ((double)lx + 0.5) * 100.0; sum_y += ((double)ly + 0.5) * 100.0;
        sum_z += ((double)lz + 0.5) * 100.0; total_mass += 100.0;
    }

    g_bodies.block_count[bid] = qt;
    g_bodies.mass[bid]        = (float)(total_mass > 1.0 ? total_mass : 100.0);
    g_bodies.com[bid][0]      = (float)(sum_x / total_mass);
    g_bodies.com[bid][1]      = (float)(sum_y / total_mass);
    g_bodies.com[bid][2]      = (float)(sum_z / total_mass);
    g_bodies.min_b[bid][0] = mn[0]; g_bodies.min_b[bid][1] = mn[1]; g_bodies.min_b[bid][2] = mn[2];
    g_bodies.max_b[bid][0] = mx[0]; g_bodies.max_b[bid][1] = mx[1]; g_bodies.max_b[bid][2] = mx[2];
    body_recompute_inertia(bid);
    g_rs.dirty_graph = 1u;
    return bid;
}

uint16_t vf_body_attach_hinge(uint16_t parent_bid, int32_t hx, int32_t hy, int32_t hz,
                              uint8_t axis, uint16_t rs_nid) {
    if (parent_bid >= VF_BODY_MAX || !g_bodies.used[parent_bid]) return 0u;
    uint8_t pdepth = (parent_bid == 0u) ? 0u : g_bodies.depth[parent_bid];
    if (pdepth >= VF_BODY_MAX_DEPTH) return 0u; /* Hard reject depth >= 2 */

    uint16_t cbid = vf_body_alloc();
    if (cbid == 0u) return 0u;

    g_bodies.flags[cbid]      = (uint8_t)(VF_BODY_F_ACTIVE | VF_BODY_F_CHILD);
    g_bodies.parent_id[cbid]  = (uint8_t)parent_bid;
    g_bodies.depth[cbid]      = (uint8_t)(pdepth + 1u);
    g_bodies.joint_axis[cbid] = (uint8_t)(axis % 6u);
    g_bodies.joint_mode[cbid] = VF_HINGE_MODE_SERVO;
    g_bodies.rs_node_id[cbid] = rs_nid;

    float av[3];
    vf_axis_vec3(g_bodies.joint_axis[cbid], av);
    g_bodies.pivot_parent[cbid][0] = (float)hx + 0.5f + av[0];
    g_bodies.pivot_parent[cbid][1] = (float)hy + 0.5f + av[1];
    g_bodies.pivot_parent[cbid][2] = (float)hz + 0.5f + av[2];
    g_bodies.pivot_child[cbid][0] = g_bodies.pivot_child[cbid][1] = g_bodies.pivot_child[cbid][2] = 0.5f;

    /* Initial world placement */
    float p_rot[3], c_rot[3];
    vf_quat_rot_vec3(p_rot, g_bodies.quat[parent_bid], g_bodies.pivot_parent[cbid]);
    vf_quat_rot_vec3(c_rot, g_bodies.quat[parent_bid], g_bodies.pivot_child[cbid]);
    for (int k = 0; k < 3; ++k) {
        g_bodies.pos[cbid][k] = g_bodies.prev_pos[cbid][k] =
            g_bodies.pos[parent_bid][k] + p_rot[k] - c_rot[k];
    }
    memcpy(g_bodies.quat[cbid], g_bodies.quat[parent_bid], 16u);
    memcpy(g_bodies.prev_quat[cbid], g_bodies.quat[parent_bid], 16u);
    return cbid;
}

void vf_body_detach_hinge_node(uint16_t rs_nid) {
    if (rs_nid == VF_RS_NONE) return;
    for (uint16_t i = 1u; i < VF_BODY_MAX; ++i) {
        if (g_bodies.used[i] && (g_bodies.flags[i] & VF_BODY_F_CHILD) && g_bodies.rs_node_id[i] == rs_nid) {
            vf_body_free(i);
        }
    }
}

int vf_body_toggle_drydock(uint16_t bid) {
    if (bid == 0u || bid >= VF_BODY_MAX || !g_bodies.used[bid]) return -1;
    g_bodies.flags[bid] ^= VF_BODY_F_DRYDOCK;
    if (g_bodies.flags[bid] & VF_BODY_F_DRYDOCK) {
        memset(g_bodies.vel[bid], 0, 12u);
        memset(g_bodies.ang_vel[bid], 0, 12u);
    }
    return (g_bodies.flags[bid] & VF_BODY_F_DRYDOCK) ? 1 : 0;
}

int vf_body_set_drydock(uint16_t bid, int on) {
    if (bid == 0u || bid >= VF_BODY_MAX || !g_bodies.used[bid]) return -1;
    if (on) {
        g_bodies.flags[bid] |= VF_BODY_F_DRYDOCK;
        memset(g_bodies.vel[bid], 0, 12u);
        memset(g_bodies.ang_vel[bid], 0, 12u);
    } else {
        g_bodies.flags[bid] &= (uint8_t)~VF_BODY_F_DRYDOCK;
    }
    return 0;
}

int vf_body_set_rot_euler(uint16_t bid, float yaw_deg, float pitch_deg, float roll_deg) {
    if (bid == 0u || bid >= VF_BODY_MAX || !g_bodies.used[bid]) return -1;
    const float D2R = VF_PI_F / 180.0f;
    vf_quat_from_euler(g_bodies.quat[bid], yaw_deg * D2R, pitch_deg * D2R, roll_deg * D2R);
    memcpy(g_bodies.prev_quat[bid], g_bodies.quat[bid], 16u);
    return 0;
}

int vf_body_toggle_hinge_mode(uint16_t rs_nid) {
    if (rs_nid == VF_RS_NONE) return -1;
    for (uint16_t i = 1u; i < VF_BODY_MAX; ++i) {
        if (g_bodies.used[i] && (g_bodies.flags[i] & VF_BODY_F_CHILD) && g_bodies.rs_node_id[i] == rs_nid) {
            g_bodies.joint_mode[i] ^= 1u;
            return (int)g_bodies.joint_mode[i];
        }
    }
    return -1;
}

static float wrap_angle_tau(float a) {
    while (a < 0.0f) a += VF_TAU_F;
    while (a >= VF_TAU_F) a -= VF_TAU_F;
    return a;
}

static void step_body_carry_player(uint16_t bid, const float prev_p[3], const float prev_q[4]) {
    float rel[3] = { g_phys.tiles[0].px[0] - prev_p[0],
                     g_phys.tiles[0].py[0] - prev_p[1],
                     g_phys.tiles[0].pz[0] - prev_p[2] };
    float loc[3];
    vf_quat_inv_rot_vec3(loc, prev_q, rel);

    float minx = (float)g_bodies.min_b[bid][0] - 0.35f;
    float maxx = (float)g_bodies.max_b[bid][0] + 1.35f;
    float maxy = (float)g_bodies.max_b[bid][1] + 1.0f;
    float minz = (float)g_bodies.min_b[bid][2] - 0.35f;
    float maxz = (float)g_bodies.max_b[bid][2] + 1.35f;
    if (loc[0] >= minx && loc[0] <= maxx && loc[2] >= minz && loc[2] <= maxz &&
        loc[1] >= maxy - 0.30f && loc[1] <= maxy + 0.25f) {
        float new_rel[3];
        vf_quat_rot_vec3(new_rel, g_bodies.quat[bid], loc);
        g_phys.tiles[0].px[0] = g_bodies.pos[bid][0] + new_rel[0];
        g_phys.tiles[0].py[0] = g_bodies.pos[bid][1] + new_rel[1];
        g_phys.tiles[0].pz[0] = g_bodies.pos[bid][2] + new_rel[2];
        g_phys.tiles[0].flags[0] |= VF_PHYS_FLAG_ONGROUND;
    }
}

void vf_body_step_all(float dt) {
    /* 1. Save previous transforms & evaluate free / drydock / locked root bodies */
    for (uint16_t i = 1u; i < VF_BODY_MAX; ++i) {
        if (!g_bodies.used[i] || !(g_bodies.flags[i] & VF_BODY_F_ACTIVE)) continue;
        memcpy(g_bodies.prev_pos[i],  g_bodies.pos[i],  12u);
        memcpy(g_bodies.prev_quat[i], g_bodies.quat[i], 16u);

        if (g_bodies.flags[i] & VF_BODY_F_CHILD) continue;

        /* Sync Mag-Lock from Anchor redstone signal */
        uint16_t anid = g_bodies.rs_node_id[i];
        if (anid != VF_RS_NONE && anid < VF_RS_MAX_NODES && g_rs.used[anid]) {
            if (g_rs.visual_power[anid] > 0u) g_bodies.flags[i] |= VF_BODY_F_LOCKED;
            else                              g_bodies.flags[i] &= (uint8_t)~VF_BODY_F_LOCKED;
        }

        if (g_bodies.flags[i] & VF_BODY_F_DRYDOCK) {
            memset(g_bodies.vel[i], 0, 12u);
            memset(g_bodies.ang_vel[i], 0, 12u);
            /* Soft level-out to horizon preserving yaw */
            float fwd_loc[3] = { 0.0f, 0.0f, 1.0f };
            float fwd_w[3];
            vf_quat_rot_vec3(fwd_w, g_bodies.quat[i], fwd_loc);
            float yaw = atan2f(fwd_w[0], fwd_w[2]);
            float q_level[4];
            vf_quat_from_euler(q_level, yaw, 0.0f, 0.0f);
            vf_quat_nlerp(g_bodies.quat[i], g_bodies.quat[i], q_level, 0.12f);
            continue;
        }
        if (g_bodies.flags[i] & VF_BODY_F_LOCKED) {
            memset(g_bodies.vel[i], 0, 12u);
            memset(g_bodies.ang_vel[i], 0, 12u);
            continue;
        }

        /* Free 6-DOF semi-implicit Euler */
        g_bodies.vel[i][1] -= 9.81f * dt;
        for (int k = 0; k < 3; ++k) g_bodies.pos[i][k] += g_bodies.vel[i][k] * dt;

        float wx = g_bodies.ang_vel[i][0], wy = g_bodies.ang_vel[i][1], wz = g_bodies.ang_vel[i][2];
        float wmag = sqrtf(wx*wx + wy*wy + wz*wz);
        if (wmag > 1e-6f) {
            float dq[4], nq[4];
            float ax[3] = { wx / wmag, wy / wmag, wz / wmag };
            vf_quat_from_axis_angle(dq, ax, wmag * dt);
            vf_quat_mul(nq, dq, g_bodies.quat[i]);
            vf_quat_norm(nq);
            memcpy(g_bodies.quat[i], nq, 16u);
        }

        /* Ground plane y = 0 elastic damping across all 8 corners of local AABB */
        float min_wy = 1e9f;
        for (int c = 0; c < 8; ++c) {
            float lc[3] = {
                (float)((c & 1) ? (g_bodies.max_b[i][0] + 1) : g_bodies.min_b[i][0]),
                (float)((c & 2) ? (g_bodies.max_b[i][1] + 1) : g_bodies.min_b[i][1]),
                (float)((c & 4) ? (g_bodies.max_b[i][2] + 1) : g_bodies.min_b[i][2])
            };
            float wc[3];
            vf_quat_rot_vec3(wc, g_bodies.quat[i], lc);
            float wy_c = g_bodies.pos[i][1] + wc[1];
            if (wy_c < min_wy) min_wy = wy_c;
        }
        if (min_wy < 0.0f) {
            g_bodies.pos[i][1] -= min_wy;
            if (g_bodies.vel[i][1] < 0.0f) g_bodies.vel[i][1] *= -0.15f;
            if (fabsf(g_bodies.vel[i][1]) < 0.15f) g_bodies.vel[i][1] = 0.0f;
            g_bodies.vel[i][0] *= 0.88f; g_bodies.vel[i][2] *= 0.88f;
            g_bodies.ang_vel[i][0] *= 0.85f; g_bodies.ang_vel[i][1] *= 0.85f; g_bodies.ang_vel[i][2] *= 0.85f;
        }
        step_body_carry_player(i, g_bodies.prev_pos[i], g_bodies.prev_quat[i]);
    }

    /* 2. Analytical kinematic update for child bodies in topological depth order (1 -> 2) */
    for (uint8_t d = 1u; d <= VF_BODY_MAX_DEPTH; ++d) {
        for (uint16_t i = 1u; i < VF_BODY_MAX; ++i) {
            if (!g_bodies.used[i] || !(g_bodies.flags[i] & VF_BODY_F_CHILD)) continue;
            if (g_bodies.depth[i] != d) continue;
            uint16_t p = g_bodies.parent_id[i];
            if (p >= VF_BODY_MAX || !g_bodies.used[p]) continue;

            uint16_t nid = g_bodies.rs_node_id[i];
            uint8_t val = (nid != VF_RS_NONE && nid < VF_RS_MAX_NODES && g_rs.used[nid])
                        ? g_rs.visual_power[nid] : 0u;

            if (g_bodies.joint_mode[i] == VF_HINGE_MODE_SERVO) {
                float target = (float)val * (VF_TAU_F / 256.0f);
                g_bodies.joint_target[i] = target;
                float diff = target - g_bodies.joint_angle[i];
                if (diff > VF_PI_F)  diff -= VF_TAU_F;
                if (diff < -VF_PI_F) diff += VF_TAU_F;
                float max_step = 4.0f * dt;
                if (fabsf(diff) <= max_step) g_bodies.joint_angle[i] = target;
                else g_bodies.joint_angle[i] = wrap_angle_tau(g_bodies.joint_angle[i] + ((diff > 0.0f) ? max_step : -max_step));
            } else {
                int8_t s = (int8_t)val; /* 0=stop, +1..+127=CW, -1..-128=CCW */
                g_bodies.joint_angle[i] = wrap_angle_tau(g_bodies.joint_angle[i] + (float)s * (0.04f * dt));
            }

            float av[3], q_loc[4];
            vf_axis_vec3(g_bodies.joint_axis[i], av);
            vf_quat_from_axis_angle(q_loc, av, g_bodies.joint_angle[i]);
            vf_quat_mul(g_bodies.quat[i], g_bodies.quat[p], q_loc);
            vf_quat_norm(g_bodies.quat[i]);

            float pp_w[3], pc_w[3];
            vf_quat_rot_vec3(pp_w, g_bodies.quat[p], g_bodies.pivot_parent[i]);
            vf_quat_rot_vec3(pc_w, g_bodies.quat[i], g_bodies.pivot_child[i]);
            for (int k = 0; k < 3; ++k) g_bodies.pos[i][k] = g_bodies.pos[p][k] + pp_w[k] - pc_w[k];

            step_body_carry_player(i, g_bodies.prev_pos[i], g_bodies.prev_quat[i]);
        }
    }
}

void vf_body_build_render_xforms(vf_vk_body_xform_t *out64, float alpha) {
    if (!out64) return;
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    for (uint32_t i = 0u; i < VF_BODY_MAX; ++i) {
        if (i == 0u || !g_bodies.used[i]) {
            out64[i].pos_scale[0] = out64[i].pos_scale[1] = out64[i].pos_scale[2] = 0.0f;
            out64[i].pos_scale[3] = 1.0f;
            vf_quat_identity(out64[i].quat);
        } else {
            out64[i].pos_scale[0] = g_bodies.prev_pos[i][0] + (g_bodies.pos[i][0] - g_bodies.prev_pos[i][0]) * alpha;
            out64[i].pos_scale[1] = g_bodies.prev_pos[i][1] + (g_bodies.pos[i][1] - g_bodies.prev_pos[i][1]) * alpha;
            out64[i].pos_scale[2] = g_bodies.prev_pos[i][2] + (g_bodies.pos[i][2] - g_bodies.prev_pos[i][2]) * alpha;
            out64[i].pos_scale[3] = 1.0f;
            vf_quat_nlerp(out64[i].quat, g_bodies.prev_quat[i], g_bodies.quat[i], alpha);
        }
    }
}
