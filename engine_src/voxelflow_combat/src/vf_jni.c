#ifdef VF_BUILD_JNI
#include <jni.h>
#include <stdlib.h>
#include <string.h>
#include "vf_combat.h"
#include "vf_net.h"
#include "vf_log.h"
#include "vf_dag.h"
#include "vf_ai.h"
#include "vf_sdf_svo.h"
#include "vf_anim.h"
#include "vf_inventory.h"
#include "vf_gl46_items.h"
#include "vf_duelist.h"
#include "vf_render_bench.h"
#include "vf_gl46.h"
#include "vf_world_render.h"
#include "vf_voxel_engine.h"
#include "vf_gl46_menu.h"
#include "vf_ui.h"
#include "vf_stone_world.h"

static vf_combat_world_t *g_world = NULL;
static vf_net_clock_t     g_clock;
static vf_ai_brain_t     *g_brain = NULL;

static void throw_if_error(JNIEnv *env) {
    const char *err = vf_log_last_error();
    if (err && err[0]) {
        jclass ex = (*env)->FindClass(env, "java/lang/IllegalStateException");
        if (ex) (*env)->ThrowNew(env, ex, err);
        vf_log_clear_error();
    }
}

static void ensure_world_allocated(void) {
    if (!g_world) {
        size_t sz = (sizeof(vf_combat_world_t) + 63u) & ~63u;
        g_world = (vf_combat_world_t *)aligned_alloc(64, sz);
        if (g_world) {
            memset(g_world, 0, sz);
            vf_world_init(g_world);
        }
    }
    if (!g_brain) {
        size_t bsz = (sizeof(vf_ai_brain_t) + 63u) & ~63u;
        g_brain = (vf_ai_brain_t *)aligned_alloc(64, bsz);
        if (g_brain) vf_ai_init_random(g_brain, 2026);
    }
}

JNIEXPORT jstring JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_initWorld(JNIEnv *env, jclass cls,
                                                          jfloat baseTps, jint maxRewindMs)
{
    (void)cls;
    ensure_world_allocated();
    if (!g_world) {
        VF_LOGE("Out of memory allocating vf_combat_world_t");
        throw_if_error(env);
        return (*env)->NewStringUTF(env, "ERROR");
    }
    vf_world_init(g_world);
    vf_net_clock_init(&g_clock, baseTps, (uint32_t)maxRewindMs);
    return (*env)->NewStringUTF(env, vf_simd_backend_name(g_world->simd_backend));
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_setTimeScale(JNIEnv *env, jclass cls, jfloat scale)
{
    (void)env; (void)cls;
    vf_net_clock_set_timescale(&g_clock, scale);
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_forgeWeapon(JNIEnv *env, jclass cls,
                                                            jint weaponClass, jintArray ores7, jint existingId)
{
    (void)cls;
    ensure_world_allocated();
    if (!g_world || !ores7) return -1;
    jint buf[VF_ORE_COUNT];
    jsize len = (*env)->GetArrayLength(env, ores7);
    if (len < (jsize)VF_ORE_COUNT) return -1;
    (*env)->GetIntArrayRegion(env, ores7, 0, (jsize)VF_ORE_COUNT, buf);
    uint16_t ores[VF_ORE_COUNT];
    for (uint32_t i = 0; i < VF_ORE_COUNT; ++i) ores[i] = (uint16_t)(buf[i] < 0 ? 0 : (buf[i] > 256 ? 256 : buf[i]));
    uint16_t id = vf_forge_weapon(g_world, (uint8_t)weaponClass, ores, (int32_t)existingId);
    return (jint)id;
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_readWeaponSpec(JNIEnv *env, jclass cls,
                                                               jint weaponId, jobject out32Bytes)
{
    (void)cls;
    ensure_world_allocated();
    if (!g_world || !out32Bytes || weaponId < 0 || (uint32_t)weaponId >= VF_MAX_WEAPONS) return -1;
    float *out = (float *)(*env)->GetDirectBufferAddress(env, out32Bytes);
    if (!out) return -1;
    const vf_weapon_spec_t *w = &g_world->weapons[weaponId];
    out[0] = -w->damage;
    out[1] = w->range;
    out[2] = -w->cost;
    out[3] = w->silver_mult;
    out[4] = w->artifact_power;
    out[5] = w->mana_efficiency;
    uint32_t *uout = (uint32_t *)out;
    uout[6] = (uint32_t)w->windup_ticks | ((uint32_t)w->max_durability << 16);
    uout[7] = (uint32_t)w->weapon_class | ((uint32_t)w->artifact_slots << 8);
    return 0;
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_spawnEntity(JNIEnv *env, jclass cls,
                                                            jfloat x, jfloat y, jfloat z,
                                                            jfloat stamMax, jfloat manaMax,
                                                            jint wpnId, jint flags)
{
    (void)env; (void)cls;
    if (!g_world) return -1;
    uint32_t id = vf_entity_spawn(g_world, x, y, z, stamMax, manaMax, (uint16_t)wpnId, (uint32_t)flags);
    return (id == UINT32_MAX) ? -1 : (jint)id;
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_loadAiWeights(JNIEnv *env, jclass cls, jstring path)
{
    (void)cls;
    if (!g_brain || !path) return -1;
    const char *cpath = (*env)->GetStringUTFChars(env, path, NULL);
    if (!cpath) return -1;
    int rc = vf_ai_load_weights(g_brain, cpath);
    (*env)->ReleaseStringUTFChars(env, path, cpath);
    return (jint)rc;
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_applyInputDirect(JNIEnv *env, jclass cls,
                                                                 jobject directByteBuffer)
{
    (void)cls;
    if (!g_world || !directByteBuffer) {
        VF_LOGE("applyInputDirect called before initWorld or with null buffer");
        throw_if_error(env);
        return -1;
    }
    const vf_net_input_packet_t *pkt =
        (const vf_net_input_packet_t *)(*env)->GetDirectBufferAddress(env, directByteBuffer);
    int rc = vf_net_apply_input(g_world, pkt);
    if (rc != 0) throw_if_error(env);
    return rc;
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_readEntityStateDirect(JNIEnv *env, jclass cls,
                                                                      jint entityId, jobject out32Bytes)
{
    (void)cls;
    if (!g_world || !out32Bytes || entityId < 0 || (uint32_t)entityId >= g_world->entity_count) return -1;
    float *out = (float *)(*env)->GetDirectBufferAddress(env, out32Bytes);
    if (!out) return -1;
    uint32_t id = (uint32_t)entityId;
    uint32_t ti = id >> VF_TILE_SHIFT, ln = id & VF_TILE_MASK;
    const vf_combat_tile_t *t = &g_world->tiles[ti];
    out[0] = t->pos_x[ln];
    out[1] = t->pos_y[ln];
    out[2] = t->pos_z[ln];
    out[3] = t->stamina[ln];
    out[4] = t->mana[ln];
    uint32_t *uout = (uint32_t *)out;
    uout[5] = t->flags[ln];
    uout[6] = (uint32_t)t->atk_phase[ln] | ((uint32_t)t->attack_sector[ln] << 8) | ((uint32_t)t->block_sector[ln] << 16);
    uout[7] = (uint32_t)t->move_dir[ln];
    return 0;
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stepTick(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    if (g_world) vf_net_tick(g_world, &g_clock);
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_bakeSwordSurface(JNIEnv *env, jclass cls,
                                                                 jint weaponClass, jintArray ores7,
                                                                 jobject outQuadsDirect, jint maxQuads,
                                                                 jobject outIcon64Direct)
{
    (void)cls;
    if (!ores7 || !outQuadsDirect || maxQuads <= 0) return 0;
    jint buf[VF_ORE_COUNT];
    if ((*env)->GetArrayLength(env, ores7) < (jsize)VF_ORE_COUNT) return 0;
    (*env)->GetIntArrayRegion(env, ores7, 0, (jsize)VF_ORE_COUNT, buf);

    vf_sdf_sword_params_t p;
    memset(&p, 0, sizeof(p));
    for (uint32_t i = 0; i < VF_ORE_COUNT; ++i) {
        p.ores[i] = (uint16_t)(buf[i] < 0 ? 0 : (buf[i] > 256 ? 256 : buf[i]));
    }
    p.length_scale = (weaponClass == VF_WPN_CLASS_SPEAR) ? 1.25f : 1.0f;
    p.width_scale  = (weaponClass == VF_WPN_CLASS_AXE || weaponClass == VF_WPN_CLASS_HAMMER) ? 1.2f : 1.0f;
    p.guard_scale  = (weaponClass == VF_WPN_CLASS_SHIELD) ? 1.4f : 1.0f;
    p.curve        = (weaponClass == VF_WPN_CLASS_KATANA) ? 0.22f : 0.0f;
    p.fuller_depth = 0.8f;
    p.seed         = 101u;

    vf_svo_quad_t *quads = (vf_svo_quad_t *)(*env)->GetDirectBufferAddress(env, outQuadsDirect);
    uint32_t *icon = outIcon64Direct ? (uint32_t *)(*env)->GetDirectBufferAddress(env, outIcon64Direct) : NULL;
    if (!quads) return 0;
    uint32_t cnt = vf_sdf_bake_weapon_surface((uint8_t)weaponClass, &p, quads, (uint32_t)maxQuads, icon);
    return (jint)cnt;
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_getOreColor(JNIEnv *env, jclass cls, jint material, jint shade)
{
    (void)env; (void)cls;
    return (jint)vf_ore_palette_rgba((uint8_t)material, (uint8_t)shade);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_applyPosePreset(JNIEnv *env, jclass cls, jint presetId)
{
    (void)env; (void)cls;
    vf_anim_apply_preset((int)presetId);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_setBoneCtrl(JNIEnv *env, jclass cls,
                                                            jint boneIdx,
                                                            jfloat rx, jfloat ry, jfloat rz,
                                                            jfloat slideU, jfloat slideV, jfloat stretchY)
{
    (void)env; (void)cls;
    vf_bone_ctrl_t c = { rx, ry, rz, slideU, slideV, stretchY };
    vf_anim_set_bone_ctrl((int)boneIdx, &c);
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_getBoneCtrl(JNIEnv *env, jclass cls,
                                                            jint boneIdx, jobject out24Bytes)
{
    (void)cls;
    if (!out24Bytes) return -1;
    float *dst = (float *)(*env)->GetDirectBufferAddress(env, out24Bytes);
    if (!dst) return -1;
    vf_bone_ctrl_t c;
    vf_anim_get_bone_ctrl((int)boneIdx, &c);
    dst[0] = c.rot_x_deg; dst[1] = c.rot_y_deg; dst[2] = c.rot_z_deg;
    dst[3] = c.slide_u;   dst[4] = c.slide_v;   dst[5] = c.stretch_y;
    return 0;
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_evalPlayerPose(JNIEnv *env, jclass cls, jobject out240Bytes)
{
    (void)cls;
    if (!out240Bytes) return -1;
    vf_anim_pose_out_t *out = (vf_anim_pose_out_t *)(*env)->GetDirectBufferAddress(env, out240Bytes);
    if (!out) return -1;
    vf_anim_eval_pose(out);
    return 0;
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_setAnimMode(JNIEnv *env, jclass cls, jint mode)
{
    (void)env; (void)cls;
    vf_anim_set_mode((int)mode);
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_getAnimMode(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return (jint)vf_anim_get_mode();
}

JNIEXPORT jfloat JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_getAnimStamina(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return (jfloat)vf_anim_get_stamina();
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stepLiveAnim(JNIEnv *env, jclass cls,
                                                             jfloat dt, jfloat vx, jfloat vy, jfloat vz,
                                                             jfloat yawDeg, jfloat pitchDeg,
                                                             jboolean onGround, jboolean sprinting,
                                                             jboolean crouching, jboolean swinging,
                                                             jboolean hasTarget, jfloat tx, jfloat ty, jfloat tz)
{
    (void)env; (void)cls;
    vf_anim_live_input_t in;
    in.dt = dt;
    in.vel_x = vx; in.vel_y = vy; in.vel_z = vz;
    in.yaw_deg = yawDeg; in.pitch_deg = pitchDeg;
    in.on_ground = onGround ? 1 : 0;
    in.sprinting = sprinting ? 1 : 0;
    in.crouching = crouching ? 1 : 0;
    in.swinging  = swinging ? 1 : 0;
    in.has_target_block = hasTarget ? 1 : 0;
    in.target_rel_x = tx; in.target_rel_y = ty; in.target_rel_z = tz;
    vf_anim_step_live(&in);
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invToggleCombatMode(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return (jint)vf_inv_toggle_combat_mode();
}

JNIEXPORT jboolean JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invIsCombatMode(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return vf_inv_is_combat_mode() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invSelectSlot(JNIEnv *env, jclass cls, jint slotIdx)
{
    (void)env; (void)cls;
    return (jint)vf_inv_select_slot((int)slotIdx);
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invGetActiveSlot(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return (jint)vf_inv_get_active_slot();
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invSpawnFromForge(JNIEnv *env, jclass cls,
                                                                  jint weaponClass, jintArray ores7,
                                                                  jstring customName,
                                                                  jfloat px, jfloat py, jfloat pz, jfloat yawDeg)
{
    (void)cls;
    uint16_t uores[7] = {0};
    if (ores7 && (*env)->GetArrayLength(env, ores7) >= 7) {
        jint buf[7];
        (*env)->GetIntArrayRegion(env, ores7, 0, 7, buf);
        for (int i = 0; i < 7; ++i) uores[i] = (uint16_t)(buf[i] < 0 ? 0 : (buf[i] > 256 ? 256 : buf[i]));
    }
    const char *cname = customName ? (*env)->GetStringUTFChars(env, customName, NULL) : NULL;
    int slot = vf_inv_spawn_from_forge((int)weaponClass, uores, cname, px, py, pz, yawDeg);
    if (cname) (*env)->ReleaseStringUTFChars(env, customName, cname);
    return (jint)slot;
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invDropActive(JNIEnv *env, jclass cls,
                                                            jfloat px, jfloat py, jfloat pz, jfloat yawDeg)
{
    (void)env; (void)cls;
    return (jint)vf_inv_drop_active(px, py, pz, yawDeg);
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invPickupNearest(JNIEnv *env, jclass cls,
                                                               jfloat px, jfloat py, jfloat pz)
{
    (void)env; (void)cls;
    return (jint)vf_inv_pickup_nearest(px, py, pz);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invStepGround(JNIEnv *env, jclass cls, jfloat dt)
{
    (void)env; (void)cls;
    vf_inv_step_ground(dt);
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invGetGroundCount(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return (jint)vf_inv_get_ground_count();
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_gl46RenderGroundItems(JNIEnv *env, jclass cls,
                                                                      jobject vp16Direct,
                                                                      jfloat camX, jfloat camY, jfloat camZ)
{
    (void)cls;
    if (!vp16Direct) return;
    const float *vp = (const float *)(*env)->GetDirectBufferAddress(env, vp16Direct);
    if (vp) vf_gl46_render_ground_items(vp, camX, camY, camZ);
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invSwapSlots(JNIEnv *env, jclass cls, jint a, jint b)
{
    (void)env; (void)cls;
    return (jint)vf_inv_swap_slots((int)a, (int)b);
}

JNIEXPORT jboolean JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invIsSlotOccupied(JNIEnv *env, jclass cls, jint slotIdx)
{
    (void)env; (void)cls;
    const vf_c_weapon_item_t *it = vf_inv_get_slot((int)slotIdx);
    return (it && it->occupied) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invGetSlotClass(JNIEnv *env, jclass cls, jint slotIdx)
{
    (void)env; (void)cls;
    const vf_c_weapon_item_t *it = vf_inv_get_slot((int)slotIdx);
    return (it && it->occupied) ? (jint)it->weapon_class : -1;
}

JNIEXPORT jstring JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invGetSlotName(JNIEnv *env, jclass cls, jint slotIdx)
{
    (void)cls;
    const vf_c_weapon_item_t *it = vf_inv_get_slot((int)slotIdx);
    if (!it || !it->occupied) return (*env)->NewStringUTF(env, "");
    return (*env)->NewStringUTF(env, it->custom_name);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_gl46RenderCombatInventory(JNIEnv *env, jclass cls,
                                                                            jint fbW, jint fbH,
                                                                            jfloat normMx, jfloat normMy,
                                                                            jfloat timeSec, jint hoveredSlot)
{
    (void)env; (void)cls;
    vf_gl46_render_combat_inventory((int)fbW, (int)fbH, normMx, normMy, timeSec, (int)hoveredSlot);
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invSave(JNIEnv *env, jclass cls, jstring path)
{
    (void)cls;
    if (!path) return -1;
    const char *cpath = (*env)->GetStringUTFChars(env, path, NULL);
    int r = vf_inv_save(cpath);
    if (cpath) (*env)->ReleaseStringUTFChars(env, path, cpath);
    return (jint)r;
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invLoad(JNIEnv *env, jclass cls, jstring path)
{
    (void)cls;
    if (!path) return -1;
    const char *cpath = (*env)->GetStringUTFChars(env, path, NULL);
    int r = vf_inv_load(cpath);
    if (cpath) (*env)->ReleaseStringUTFChars(env, path, cpath);
    return (jint)r;
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_invGetSlotOres(JNIEnv *env, jclass cls, jint slotIdx, jintArray out7)
{
    (void)cls;
    if (!out7 || (*env)->GetArrayLength(env, out7) < 7) return -1;
    const vf_c_weapon_item_t *it = vf_inv_get_slot((int)slotIdx);
    if (!it || !it->occupied) return -1;
    jint buf[7];
    for (int i = 0; i < 7; ++i) buf[i] = (jint)it->ores[i];
    (*env)->SetIntArrayRegion(env, out7, 0, 7, buf);
    return 0;
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_duelistSpawn(JNIEnv *env, jclass cls,
                                                           jfloat x, jfloat y, jfloat z, jfloat yawDeg)
{
    (void)env; (void)cls;
    return (jint)vf_duelist_spawn(x, y, z, yawDeg);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_duelistClear(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    vf_duelist_clear();
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_duelistTick(JNIEnv *env, jclass cls,
                                                            jfloat tickDt, jfloat playerX, jfloat playerZ)
{
    (void)env; (void)cls;
    vf_duelist_tick(tickDt, playerX, playerZ);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_gl46RenderDuelists(JNIEnv *env, jclass cls,
                                                                   jobject vp16Direct,
                                                                   jfloat camX, jfloat camY, jfloat camZ)
{
    (void)cls;
    if (!vp16Direct) return;
    const float *vp = (const float *)(*env)->GetDirectBufferAddress(env, vp16Direct);
    if (vp) vf_gl46_render_duelists(vp, camX, camY, camZ);
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_renderBenchToggle(JNIEnv *env, jclass cls,
                                                                  jfloat ox, jfloat oy, jfloat oz)
{
    (void)env; (void)cls;
    return (jint)vf_render_bench_toggle(ox, oy, oz);
}

JNIEXPORT jboolean JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_renderBenchIsEnabled(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return vf_render_bench_is_enabled() ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_renderBenchDraw(JNIEnv *env, jclass cls,
                                                                jobject vp16Direct,
                                                                jfloat cx, jfloat cy, jfloat cz,
                                                                jfloat dx, jfloat dy, jfloat dz)
{
    (void)cls;
    if (!vp16Direct) return;
    const float *vp = (const float *)(*env)->GetDirectBufferAddress(env, vp16Direct);
    if (vp) vf_render_bench_draw(vp, cx, cy, cz, dx, dy, dz);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_renderBenchGetStats(JNIEnv *env, jclass cls, jobject out24Bytes)
{
    (void)cls;
    if (!out24Bytes) return;
    vf_render_bench_stats_t st;
    vf_render_bench_get_stats(&st);
    void *dst = (*env)->GetDirectBufferAddress(env, out24Bytes);
    if (dst) memcpy(dst, &st, sizeof(st));
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_glInitWorldRenderer(JNIEnv *env, jclass cls,
                                                                    jint maxFaces, jint maxSections,
                                                                    jint texSize, jint texLayers)
{
    (void)env; (void)cls; (void)maxFaces; (void)maxSections;
    return (jint)vf_world_gl_init((uint32_t)texSize, (uint32_t)texLayers);
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_glUploadSpriteBC1(JNIEnv *env, jclass cls,
                                                                  jint layer, jobject rgbaDirect,
                                                                  jint width, jint height)
{
    (void)cls;
    if (!rgbaDirect) return -1;
    const uint8_t *px = (const uint8_t *)(*env)->GetDirectBufferAddress(env, rgbaDirect);
    if (!px) return -1;
    return (jint)vf_world_gl_upload_sprite_bc1((uint32_t)layer, px, (uint32_t)width, (uint32_t)height);
}

JNIEXPORT jboolean JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_worldHasSection(JNIEnv *env, jclass cls, jint sx, jint sy, jint sz)
{
    (void)env; (void)cls;
    return vf_world_has_section((int32_t)sx, (int32_t)sy, (int32_t)sz) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_worldInvalidateSection(JNIEnv *env, jclass cls, jint sx, jint sy, jint sz)
{
    (void)env; (void)cls;
    vf_world_invalidate_section((int32_t)sx, (int32_t)sy, (int32_t)sz);
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_worldMeshAndUpload(JNIEnv *env, jclass cls,
                                                                   jint sx, jint sy, jint sz,
                                                                   jobject packedInputDirect)
{
    (void)cls;
    if (!packedInputDirect) return -1;
    const uint8_t *buf = (const uint8_t *)(*env)->GetDirectBufferAddress(env, packedInputDirect);
    if (!buf) return -1;
    return (jint)vf_world_mesh_and_upload((int32_t)sx, (int32_t)sy, (int32_t)sz, buf);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_worldDrawSolid(JNIEnv *env, jclass cls,
                                                               jobject vp16Direct,
                                                               jfloat camX, jfloat camY, jfloat camZ,
                                                               jfloat dirX, jfloat dirY, jfloat dirZ,
                                                               jfloat fogR, jfloat fogG, jfloat fogB,
                                                               jfloat timeOfDay, jfloat renderDistBlocks)
{
    (void)cls;
    if (!vp16Direct) return;
    const float *vp = (const float *)(*env)->GetDirectBufferAddress(env, vp16Direct);
    if (vp) vf_world_draw_solid(vp, camX, camY, camZ, dirX, dirY, dirZ, fogR, fogG, fogB, timeOfDay, renderDistBlocks);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_worldReset(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    vf_world_gl_reset();
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_worldGetSectionCount(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return (jint)vf_world_get_section_count();
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_worldGetFaceCount(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return (jint)vf_world_get_face_count();
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_vxInit(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return (jint)vf_vx_init();
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_vxSetBlockTextures(JNIEnv *env, jclass cls,
                                                                   jint grass, jint dirt, jint stone,
                                                                   jint sand, jint glow, jint wood)
{
    (void)env; (void)cls;
    vf_vx_set_block_textures((uint16_t)grass, (uint16_t)dirt, (uint16_t)stone,
                             (uint16_t)sand, (uint16_t)glow, (uint16_t)wood);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_vxStep(JNIEnv *env, jclass cls,
                                                       jfloat dt, jfloat fwd, jfloat strafe,
                                                       jint jump, jint crouch, jint toggleFly,
                                                       jfloat yawDeg, jfloat pitchDeg, jint renderDistChunks)
{
    (void)env; (void)cls;
    vf_vx_step(dt, fwd, strafe, jump, crouch, toggleFly, yawDeg, pitchDeg, renderDistChunks);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_vxBreakBlock(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    vf_vx_break_block();
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_vxPlaceBlock(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    vf_vx_place_block();
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_vxSelectBlock(JNIEnv *env, jclass cls, jint blkId)
{
    (void)env; (void)cls;
    vf_vx_select_block((uint8_t)blkId);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_vxDraw(JNIEnv *env, jclass cls,
                                                       jobject vp16Direct,
                                                       jfloat dirX, jfloat dirY, jfloat dirZ,
                                                       jfloat timeOfDay, jfloat renderDistBlocks)
{
    (void)cls;
    if (!vp16Direct) return;
    const float *vp = (const float *)(*env)->GetDirectBufferAddress(env, vp16Direct);
    if (vp) vf_vx_draw(vp, dirX, dirY, dirZ, timeOfDay, renderDistBlocks);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_vxGetStats(JNIEnv *env, jclass cls, jobject out68Bytes)
{
    (void)cls;
    if (!out68Bytes) return;
    vf_vx_stats_t st;
    vf_vx_get_stats(&st);
    void *dst = (*env)->GetDirectBufferAddress(env, out68Bytes);
    if (dst) memcpy(dst, &st, sizeof(st));
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_gl46RenderMainMenu(JNIEnv *env, jclass cls,
                                                                   jint fbW, jint fbH,
                                                                   jfloat mx, jfloat my, jint mouseDown)
{
    (void)env; (void)cls;
    return (jint)vf_gl46_render_main_menu((int)fbW, (int)fbH, mx, my, (int)mouseDown);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneInit(JNIEnv *env, jclass cls,
                                                          jint dirtTex, jint cobbleTex, jint stoneTex,
                                                          jstring savePath)
{
    (void)cls;
    const char *cpath = savePath ? (*env)->GetStringUTFChars(env, savePath, NULL) : NULL;
    vf_stone_init((uint16_t)dirtTex, (uint16_t)cobbleTex, (uint16_t)stoneTex, cpath);
    if (cpath) (*env)->ReleaseStringUTFChars(env, savePath, cpath);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneSave(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    vf_stone_save();
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneBreak(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    vf_stone_break();
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stonePlace(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    vf_stone_place();
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneSelect(JNIEnv *env, jclass cls, jint slot1to3)
{
    (void)env; (void)cls;
    vf_stone_select((int)slot1to3);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneStep(JNIEnv *env, jclass cls,
                                                          jfloat dt, jfloat fwd, jfloat strafe,
                                                          jint up, jint down, jint fast, jint toggleFly,
                                                          jfloat yawDeg, jfloat pitchDeg, jint renderDistChunks)
{
    (void)env; (void)cls;
    vf_stone_step(dt, fwd, strafe, (int)up, (int)down, (int)fast, (int)toggleFly, yawDeg, pitchDeg, (int)renderDistChunks);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneThrowItem(JNIEnv *env, jclass cls,
                                                               jfloat yawDeg, jfloat pitchDeg)
{
    (void)env; (void)cls;
    vf_stone_throw_item(yawDeg, pitchDeg);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneDraw(JNIEnv *env, jclass cls,
                                                          jint fbW, jint fbH,
                                                          jfloat yawDeg, jfloat pitchDeg, jint renderDistChunks)
{
    (void)env; (void)cls;
    vf_stone_draw((int)fbW, (int)fbH, yawDeg, pitchDeg, (int)renderDistChunks);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneDrawHud(JNIEnv *env, jclass cls,
                                                             jint fbW, jint fbH, jint fps)
{
    (void)env; (void)cls;
    float p[3] = {0, 0, 0};
    vf_stone_get_pos(p);
    vf_gl46_draw_hud((int)fbW, (int)fbH, (int)fps, p[0], p[1], p[2],
                     vf_stone_get_sec_count(), vf_stone_is_gl_ok(), vf_stone_get_selected());
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneSetDestroyStages(JNIEnv *env, jclass cls, jintArray stages10)
{
    (void)cls;
    if (!stages10) return;
    jint buf[10];
    jsize n = (*env)->GetArrayLength(env, stages10);
    if (n > 10) n = 10;
    for (int i = 0; i < 10; ++i) buf[i] = -1;
    if (n > 0) (*env)->GetIntArrayRegion(env, stages10, 0, n, buf);
    vf_stone_set_destroy_stages(buf);
}

JNIEXPORT jint JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneIsGlOk(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return (jint)vf_stone_is_gl_ok();
}


JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneUploadSkyTextures(JNIEnv *env, jclass cls,
                                                                       jobject sunRgba32, jobject moonRgba32)
{
    (void)cls;
    const uint8_t *sun  = sunRgba32  ? (const uint8_t *)(*env)->GetDirectBufferAddress(env, sunRgba32)  : NULL;
    const uint8_t *moon = moonRgba32 ? (const uint8_t *)(*env)->GetDirectBufferAddress(env, moonRgba32) : NULL;
    vf_stone_upload_sky_textures(sun, moon);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneGetSkyClear(JNIEnv *env, jclass cls, jfloatArray out3)
{
    (void)cls;
    if (!out3 || (*env)->GetArrayLength(env, out3) < 3) return;
    float rgb[3] = { 0.0f, 0.0f, 0.0f };
    vf_stone_get_sky_clear(rgb);
    (*env)->SetFloatArrayRegion(env, out3, 0, 3, rgb);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_gl46DrawDevTilde(JNIEnv *env, jclass cls,
                                                                 jint fbW, jint fbH,
                                                                 jfloat mx, jfloat my, jint mouseDown)
{
    (void)env; (void)cls;
    float u = vf_stone_get_time_u();
    float s = vf_stone_get_time_scale();
    vf_gl46_draw_dev_tilde((int)fbW, (int)fbH, mx, my, (int)mouseDown, &u, &s);
    vf_stone_set_time_u(u);
    vf_stone_set_time_scale(s);
}


JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneSetBlur(JNIEnv *env, jclass cls, jfloat amount)
{
    (void)env; (void)cls;
    vf_stone_set_blur(vf_ui_get_theme()->blur_enabled ? amount : 0.0f);
}


JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_gl46SetUiCfgPath(JNIEnv *env, jclass cls, jstring path)
{
    (void)cls;
    if (!path) return;
    const char *cpath = (*env)->GetStringUTFChars(env, path, NULL);
    if (cpath) {
        vf_gl46_set_ui_cfg_path(cpath);
        (*env)->ReleaseStringUTFChars(env, path, cpath);
    }
}


JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_gl46AddScroll(JNIEnv *env, jclass cls, jfloat dy)
{
    (void)env; (void)cls;
    vf_gl46_add_scroll(dy);
}


JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_uiUploadDirtTex(JNIEnv *env, jclass cls, jobject rgba16Direct)
{
    (void)cls;
    const uint8_t *p = rgba16Direct ? (const uint8_t *)(*env)->GetDirectBufferAddress(env, rgba16Direct) : NULL;
    vf_ui_upload_dirt_tex(p);
}


JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_gl46DrawInventory(JNIEnv *env, jclass cls,
                                                                  jint fbW, jint fbH,
                                                                  jfloat mx, jfloat my,
                                                                  jint lmb, jint rmb,
                                                                  jint shift, jint ctrl,
                                                                  jint qEdge, jint key1to9)
{
    (void)env; (void)cls;
    vf_gl46_draw_inventory((int)fbW, (int)fbH, mx, my, (int)lmb, (int)rmb,
                           (int)shift, (int)ctrl, (int)qEdge, (int)key1to9);
}

JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneScrollSlot(JNIEnv *env, jclass cls, jint delta)
{
    (void)env; (void)cls;
    vf_stone_scroll_slot((int)delta);
}


JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_uiUploadIconTex(JNIEnv *env, jclass cls, jint layer, jobject rgba16Direct)
{
    (void)cls;
    const uint8_t *p = rgba16Direct ? (const uint8_t *)(*env)->GetDirectBufferAddress(env, rgba16Direct) : NULL;
    vf_ui_upload_icon_tex((uint32_t)layer, p);
}


JNIEXPORT void JNICALL
Java_com_voxelflow_nativebridge_VoxelFlowNative_stoneSetExtraTex(JNIEnv *env, jclass cls, jint sandTex, jint torchTex)
{
    (void)env; (void)cls;
    vf_stone_set_extra_tex((uint16_t)sandTex, (uint16_t)torchTex);
}

#endif
