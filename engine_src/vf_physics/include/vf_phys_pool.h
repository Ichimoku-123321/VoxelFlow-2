#ifndef VF_PHYS_POOL_H
#define VF_PHYS_POOL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Universal C11 DOD Physics Pool (AoSoA<8>, AVX1/AVX2+FMA, 60 TPS Swept AABB)
 * Eats any dynamic entity: player, items, weapons, mobs, projectiles, airships.
 * ============================================================================ */

#define VF_PHYS_LANES      8u
#define VF_PHYS_MAX_TILES  512u /* 512 * 8 = 4096 universal dynamic bodies */
#define VF_PHYS_MAX_BODIES (VF_PHYS_LANES * VF_PHYS_MAX_TILES)

enum {
    VF_BODY_NONE   = 0,
    VF_BODY_PLAYER = 1,
    VF_BODY_ITEM   = 2,
    VF_BODY_MOB    = 3,
    VF_BODY_WEAPON = 4
};

enum {
    VF_PHYS_FLAG_ACTIVE       = (1u << 0),
    VF_PHYS_FLAG_GRAVITY      = (1u << 1),
    VF_PHYS_FLAG_ONGROUND     = (1u << 2),
    VF_BODY_FLAG_FLY          = (1u << 3),
    VF_PHYS_FLAG_BAKE_ON_REST = (1u << 4),
    VF_BODY_FLAG_PICKUP       = (1u << 5),
    VF_BODY_FLAG_SEATED       = (1u << 6)
};

/* 32-byte aligned AoSoA<8> tile for AVX1 / AVX2+FMA (__m256) batch integration */
typedef struct vf_phys_tile8 {
    _Alignas(32) float    px[8], py[8], pz[8];
    _Alignas(32) float    prev_px[8], prev_py[8], prev_pz[8];
    _Alignas(32) float    vx[8], vy[8], vz[8];
    _Alignas(32) float    half_w[8], half_h[8];
    _Alignas(32) float    inv_mass[8];
    _Alignas(32) float    restitution[8];
    _Alignas(32) float    friction[8];    /* Body surface friction mu */
    _Alignas(32) float    durability[8];
    _Alignas(32) float    deform[8];      /* 0 = rest, <0 = squashed (e.g. -0.05 = -5%) */
    _Alignas(32) float    deform_vel[8];
    _Alignas(32) float    bend_x[8], bend_z[8];     /* World-space parabolic lateral bend */
    _Alignas(32) float    bend_vx[8], bend_vz[8];
    _Alignas(32) float    rot_angle[8], rot_vel[8]; /* Tumble angle & angular velocity */
    _Alignas(32) float    ttl[8];         /* Remaining lifetime in sec (< 0 = immortal) */
    _Alignas(32) float    rest_timer[8];  /* Stationary duration for weapon baking */
    _Alignas(32) uint32_t flags[8];
    _Alignas(32) uint16_t tex_layer[8];
    _Alignas(32) uint16_t item_id[8];
    _Alignas(32) uint8_t  kind[8];
    _Alignas(32) uint8_t  item_count[8];
} vf_phys_tile8_t;

typedef int   (*vf_world_solid_fn)(int32_t wx, int32_t wy, int32_t wz);
typedef int   (*vf_world_box_hits_fn)(float cx, float by, float cz, float hw, float h,
                                      int32_t out_hit[3], float *out_top_y);

typedef struct vf_phys_world {
    vf_phys_tile8_t      tiles[VF_PHYS_MAX_TILES];
    uint32_t             body_count;
    uint32_t             tick;
    vf_world_box_hits_fn box_hits;
    float                player_step_delta;
} vf_phys_world_t;
typedef float (*vf_world_friction_fn)(int32_t wx, int32_t wy, int32_t wz);
typedef void  (*vf_world_impact_fn)(int32_t wx, int32_t wy, int32_t wz, float kinetic_energy);
typedef void  (*vf_body_bake_fn)(uint32_t body_id, uint8_t kind, uint16_t tex_layer,
                                 float px, float py, float pz, float rot_y);

void     vf_phys_init(vf_phys_world_t *pw);
void     vf_phys_set_box_collider(vf_phys_world_t *pw, vf_world_box_hits_fn fn);
uint32_t vf_phys_spawn(vf_phys_world_t *pw, uint8_t kind, uint16_t tex_layer,
                       float x, float y, float z, float vx, float vy, float vz,
                       float half_w, float half_h, float mass, float restitution,
                       float durability, uint32_t flags);

uint32_t vf_phys_spawn_ex(vf_phys_world_t *pw, uint8_t kind, uint16_t tex_layer,
                          float x, float y, float z, float vx, float vy, float vz,
                          float half_w, float half_h, float mass, float restitution,
                          float friction, float durability, float ttl_sec, uint32_t flags);

/* Runtime-dispatched SIMD integration (AVX2+FMA if supported, else AVX1) */
void vf_phys_integrate_avx1(vf_phys_world_t *pw, float dt);
void vf_phys_integrate_avx2(vf_phys_world_t *pw, float dt);
void vf_phys_integrate_auto(vf_phys_world_t *pw, float dt);
int  vf_phys_has_avx2(void);

/* Exact Swept AABB collision with Coulomb ground friction, kinetic block damage & weapon baking */
void vf_phys_collide_world_ex(vf_phys_world_t *pw, float dt,
                              vf_world_solid_fn is_solid,
                              vf_world_friction_fn get_friction,
                              vf_world_impact_fn on_impact,
                              vf_body_bake_fn on_bake);

void vf_phys_collide_world(vf_phys_world_t *pw, float dt, vf_world_solid_fn is_solid);

/* Impulse-based dynamic body-vs-body AABB resolution */
typedef uint8_t (*vf_item_stack_shift_fn)(uint16_t item_id);
void vf_phys_collide_bodies_ex(vf_phys_world_t *pw, vf_world_solid_fn is_solid,
                               vf_item_stack_shift_fn get_stack_shift);
void vf_phys_collide_bodies(vf_phys_world_t *pw, vf_world_solid_fn is_solid);

#ifdef __cplusplus
}
#endif

#endif /* VF_PHYS_POOL_H */
