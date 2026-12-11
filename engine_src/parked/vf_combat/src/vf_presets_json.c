#include "vf_combat.h"
#include "vf_log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ============================================================================
 * Minimal Zero-Alloc JSON Preset Loader ("Excel" Weapons / Armor / Artifacts)
 * ============================================================================ */

static const char *skip_ws(const char *p) {
    while (*p && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == ',' || *p == ':')) ++p;
    return p;
}

static int extract_float(const char *obj_start, const char *obj_end, const char *key, float *out) {
    size_t klen = strlen(key);
    for (const char *p = obj_start; p < obj_end - klen; ++p) {
        if (*p == '"' && strncmp(p + 1, key, klen) == 0 && p[1 + klen] == '"') {
            const char *val = skip_ws(p + 2 + klen);
            *out = strtof(val, NULL);
            return 1;
        }
    }
    return 0;
}

static int extract_u32(const char *obj_start, const char *obj_end, const char *key, uint32_t *out) {
    size_t klen = strlen(key);
    for (const char *p = obj_start; p < obj_end - klen; ++p) {
        if (*p == '"' && strncmp(p + 1, key, klen) == 0 && p[1 + klen] == '"') {
            const char *val = skip_ws(p + 2 + klen);
            *out = (uint32_t)strtoul(val, NULL, 0);
            return 1;
        }
    }
    return 0;
}

static const char *find_section_array(const char *buf, const char *section_name) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", section_name);
    const char *p = strstr(buf, pat);
    if (!p) return NULL;
    return strchr(p, '[');
}

int vf_load_presets_json(vf_combat_world_t *world, const char *json_path) {
    FILE *f = fopen(json_path, "rb");
    VF_CHECK(f != NULL, -1, "Cannot open presets JSON: %s", json_path);

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    VF_CHECK(sz > 0 && sz < 1024 * 1024, -1, "Invalid JSON size: %ld", sz);

    char *buf = (char *)malloc((size_t)sz + 1);
    VF_CHECK(buf != NULL, -1, "OOM reading JSON");
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[rd] = '\0';

    int loaded = 0;

    /* Parse "weapons": [ {...}, ... ] */
    const char *arr = find_section_array(buf, "weapons");
    if (arr) {
        const char *p = arr + 1;
        const char *arr_end = strchr(arr, ']');
        while (arr_end && p < arr_end) {
            const char *os = strchr(p, '{');
            if (!os || os >= arr_end) break;
            const char *oe = strchr(os, '}');
            if (!oe) break;

            uint32_t id = 0;
            if (extract_u32(os, oe, "id", &id) && id < VF_MAX_WEAPONS) {
                vf_weapon_spec_t *w = &world->weapons[id];
                memset(w, 0, sizeof(*w));
                w->silver_mult = 1.0f;
                extract_float(os, oe, "damage", &w->damage);
                extract_float(os, oe, "cost", &w->cost);
                extract_float(os, oe, "resistance", &w->resistance);
                extract_float(os, oe, "range", &w->range);
                extract_float(os, oe, "silver_mult", &w->silver_mult);
                extract_float(os, oe, "proj_speed", &w->proj_speed);
                extract_float(os, oe, "proj_gravity", &w->proj_gravity);
                uint32_t tmp = 0;
                if (extract_u32(os, oe, "block_mask", &tmp)) w->block_sector_mask = (uint8_t)tmp;
                if (extract_u32(os, oe, "flags", &tmp))      w->flags = (uint8_t)tmp;
                loaded++;
            }
            p = oe + 1;
        }
    }

    /* Parse "armors": [ {...}, ... ] */
    arr = find_section_array(buf, "armors");
    if (arr) {
        const char *p = arr + 1;
        const char *arr_end = strchr(arr, ']');
        while (arr_end && p < arr_end) {
            const char *os = strchr(p, '{');
            if (!os || os >= arr_end) break;
            const char *oe = strchr(os, '}');
            if (!oe) break;

            uint32_t id = 0;
            if (extract_u32(os, oe, "id", &id) && id < VF_MAX_ARMORS) {
                vf_armor_spec_t *a = &world->armors[id];
                memset(a, 0, sizeof(*a));
                extract_float(os, oe, "durability", &a->max_durability);
                uint32_t zm = 0;
                if (extract_u32(os, oe, "zone_mask", &zm)) a->zone_mask = (uint8_t)zm;
                loaded++;
            }
            p = oe + 1;
        }
    }

    /* Parse "artifacts": [ {...}, ... ] */
    arr = find_section_array(buf, "artifacts");
    if (arr) {
        const char *p = arr + 1;
        const char *arr_end = strchr(arr, ']');
        while (arr_end && p < arr_end) {
            const char *os = strchr(p, '{');
            if (!os || os >= arr_end) break;
            const char *oe = strchr(os, '}');
            if (!oe) break;

            uint32_t id = 0;
            if (extract_u32(os, oe, "id", &id) && id < VF_MAX_ARTIFACTS) {
                vf_artifact_spec_t *art = &world->artifacts[id];
                memset(art, 0, sizeof(*art));
                art->spawn_weapon_id = 0xFFFFu;
                extract_float(os, oe, "mana_cost", &art->mana_cost);
                extract_float(os, oe, "stamina_cost", &art->stamina_cost);
                extract_float(os, oe, "stamina_per_sec", &art->channel_deltas[VF_CH_STAMINA_DOT]);
                extract_float(os, oe, "mana_per_sec", &art->channel_deltas[VF_CH_MANA_DOT]);
                extract_float(os, oe, "instant_mana", &art->instant_mana_delta);
                uint32_t tmp = 0;
                if (extract_u32(os, oe, "duration", &tmp))      art->duration_ticks = (uint16_t)tmp;
                if (extract_u32(os, oe, "spawn_weapon", &tmp))  art->spawn_weapon_id = (uint16_t)tmp;
                if (extract_u32(os, oe, "flags", &tmp))         art->flags = (uint8_t)tmp;
                loaded++;
            }
            p = oe + 1;
        }
    }

    free(buf);
    VF_LOGI("Loaded %d presets from %s", loaded, json_path);
    return loaded;
}
