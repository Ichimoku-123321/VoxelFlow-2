#ifndef VF_PHYSICS_INTERNAL_H
#define VF_PHYSICS_INTERNAL_H

#include "vf_redstone_internal.h"
#include "vf_phys_pool.h"
#include "vf_subspace.h"

/* L3 owned physics world & body/camera helpers */
extern vf_phys_world_t g_phys;

void on_body_bake(uint32_t body_id, uint8_t kind, uint16_t tex_layer,
                  float px, float py, float pz, float mass);
void step_fluid_physics(int jump_up, int is_fly);
void get_cam_eye_interp(float out[3], float alpha);
void get_cam_eye(float out[3]);

#endif /* VF_PHYSICS_INTERNAL_H */
