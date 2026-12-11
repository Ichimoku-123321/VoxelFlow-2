#include "vf_duelist.h"
#include "vf_combat.h"
#include <math.h>
#include <string.h>

#define VF_DEG2RAD 0.017453292519943295f

static vf_duelist_t g_duelists[VF_MAX_DUELISTS];
static int          g_duel_inited = 0;

static uint32_t xorshift32(uint32_t *s) {
    uint32_t x = *s ? *s : 0x12345678u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

void vf_duelist_clear(void) {
    memset(g_duelists, 0, sizeof(g_duelists));
    g_duel_inited = 1;
}

int vf_duelist_spawn(float x, float y, float z, float yaw_deg) {
    if (!g_duel_inited) vf_duelist_clear();
    for (int i = 0; i < VF_MAX_DUELISTS; ++i) {
        if (!g_duelists[i].active) {
            vf_duelist_t *d = &g_duelists[i];
            memset(d, 0, sizeof(*d));
            d->active     = 1;
            d->phase      = VF_DUEL_COOLDOWN;
            d->timer_ticks = 10;
            d->move_ticks = 20;
            d->rng_state  = 0x9E3779B9u ^ (uint32_t)(i * 1337 + 42);
            d->anchor_x   = x;
            d->anchor_y   = y;
            d->anchor_z   = z;
            d->x          = x;
            d->y          = y;
            d->z          = z;
            d->yaw_deg    = yaw_deg;
            d->speed_tier = 1.0f; /* Standard MC walk speed ~4.3 blocks/sec */
            for (int k = 0; k < 7; ++k) d->ores[k] = 2u;
            return i;
        }
    }
    return -1;
}

void vf_duelist_tick(float tick_dt, float player_x, float player_z) {
    if (!g_duel_inited) vf_duelist_clear();
    if (tick_dt <= 0.0f || tick_dt > 0.25f) tick_dt = 0.05f;

    /* 8 movement vectors in body-local space: 0=idle, 1=W..8=DW */
    static const float DIR_LOC[9][2] = {
        {  0.0f,       0.0f },       /* 0: Idle */
        {  0.0f,       1.0f },       /* 1: W (Forward) */
        {  0.707107f,  0.707107f },  /* 2: WA */
        {  1.0f,       0.0f },       /* 3: A (Left) */
        {  0.707107f, -0.707107f },  /* 4: AS */
        {  0.0f,      -1.0f },       /* 5: S (Back) */
        { -0.707107f, -0.707107f },  /* 6: SD */
        { -1.0f,       0.0f },       /* 7: D (Right) */
        { -0.707107f,  0.707107f }   /* 8: DW */
    };

    for (int i = 0; i < VF_MAX_DUELISTS; ++i) {
        vf_duelist_t *d = &g_duelists[i];
        if (!d->active) continue;

        /* Face toward the player */
        float to_px = player_x - d->x;
        float to_pz = player_z - d->z;
        if (to_px * to_px + to_pz * to_pz > 0.04f) {
            d->yaw_deg = atan2f(-to_px, to_pz) * 57.2957795f;
        }

        /* 1. Randomize movement direction every 16..35 ticks */
        if (d->move_ticks > 0) {
            d->move_ticks--;
        } else {
            uint32_t r = xorshift32(&d->rng_state);
            d->move_dir = (uint8_t)(r % 9u);
            d->move_ticks = (uint16_t)(16u + (r >> 8) % 20u);
        }

        /* Move at standard MC walk speed (~4.3 m/s * speed_tier), tethered gently near anchor */
        if (d->move_dir > 0 && d->move_dir <= 8) {
            float yaw_rad = d->yaw_deg * VF_DEG2RAD;
            float fwd_x = -sinf(yaw_rad), fwd_z =  cosf(yaw_rad);
            float lft_x =  cosf(yaw_rad), lft_z =  sinf(yaw_rad);

            float lx = DIR_LOC[d->move_dir][0];
            float lz = DIR_LOC[d->move_dir][1];
            float wx = lft_x * lx + fwd_x * lz;
            float wz = lft_z * lx + fwd_z * lz;

            float spd = 4.3f * d->speed_tier;
            d->x += wx * spd * tick_dt;
            d->z += wz * spd * tick_dt;

            /* Keep within 2.5m of spawn anchor so he doesn't wander off */
            float ax = d->x - d->anchor_x, az = d->z - d->anchor_z;
            float dist2 = ax * ax + az * az;
            if (dist2 > 2.5f * 2.5f) {
                float inv = 2.5f / sqrtf(dist2);
                d->x = d->anchor_x + ax * inv;
                d->z = d->anchor_z + az * inv;
            }
        }

        /* 2. Strict tick-synced attack state machine (10-tick cooldown spam!) */
        if (d->timer_ticks > 0) {
            d->timer_ticks--;
        }
        if (d->timer_ticks == 0) {
            switch (d->phase) {
                case VF_DUEL_IDLE:
                case VF_DUEL_COOLDOWN:
                    /* Attack sector strictly from current movement (0 = overhead when stationary) */
                    d->atk_sector = (d->move_dir == 0) ? 0u : vf_move_to_attack_sector(d->move_dir);
                    d->phase = VF_DUEL_WINDUP;
                    d->timer_ticks = 8;
                    break;
                case VF_DUEL_WINDUP:
                    d->phase = VF_DUEL_ACTIVE;
                    d->timer_ticks = 3;
                    break;
                case VF_DUEL_ACTIVE:
                    d->phase = VF_DUEL_RECOVERY;
                    d->timer_ticks = 6;
                    break;
                case VF_DUEL_RECOVERY:
                default:
                    d->phase = VF_DUEL_COOLDOWN;
                    d->timer_ticks = 10; /* Honest 10 Minecraft ticks cooldown */
                    break;
            }
        }
    }
}

const vf_duelist_t *vf_duelist_get_pool(int *out_cap) {
    if (!g_duel_inited) vf_duelist_clear();
    if (out_cap) *out_cap = VF_MAX_DUELISTS;
    return g_duelists;
}
