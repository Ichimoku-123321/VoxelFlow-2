#version 460

layout(std140, set = 0, binding = 9) uniform WorldUniforms {
    mat4  u_ViewProj;
    vec4  u_CamPos;
    vec4  u_FogColorEnd;
    ivec4 u_OccOriginCount;
    vec4  u_AmbientFrame;
};

layout(set = 1, binding = 0) uniform sampler2D u_GAlbedo;
layout(set = 1, binding = 1) uniform sampler2D u_GNormal;
layout(set = 1, binding = 2) uniform sampler2D u_GRelPos;
layout(set = 1, binding = 3) uniform sampler2D u_LightTex;
layout(set = 1, binding = 4) uniform sampler2D u_BloomTex;
layout(std430, set = 1, binding = 5) readonly buffer ExposureBuf {
    float g_exposure;
    float g_avg_lum;
    float g_pad0;
    float g_pad1;
};

layout(location = 0) out vec4 FragColor;

const ivec2 OFF[8] = ivec2[8](
    ivec2(-1, 0), ivec2(1, 0), ivec2(0, -1), ivec2(0, 1),
    ivec2(-1, -1), ivec2(1, -1), ivec2(-1, 1), ivec2(1, 1)
);

/* Blender 4+ AgX Tone Mapping (Troy Sobotka / Benjamin Wrensch approximation) */
vec3 agx_default_contrast_approx(vec3 x) {
    vec3 x2 = x * x;
    vec3 x4 = x2 * x2;
    return + 15.5     * x4 * x2
           - 40.14    * x4 * x
           + 31.96    * x4
           - 6.868    * x2 * x
           + 0.4298   * x2
           + 0.1191   * x
           - 0.00232;
}

vec3 agx_tonemap_punchy(vec3 val) {
    const mat3 agx_mat = mat3(
        0.842479062253094,  0.0423282422610123, 0.0423756549057051,
        0.0784335999999992, 0.878468636469772,  0.0784336,
        0.0792237451477643, 0.0791661274605434, 0.879142973793104
    );
    const mat3 agx_mat_inv = mat3(
         1.19687900512017,   -0.0528968517574562, -0.0529716355144438,
        -0.0980208811401368,  1.15190312990417,   -0.0980434501171241,
        -0.0990297440797205, -0.0989611768448433,  1.15107367264116
    );
    const float min_ev = -12.47393;
    const float max_ev =   4.026069;

    val = agx_mat * max(val, vec3(0.0));
    val = clamp(log2(max(val, vec3(1e-6))), min_ev, max_ev);
    val = (val - min_ev) / (max_ev - min_ev);
    val = agx_default_contrast_approx(val);
    val = agx_mat_inv * val;

    /* Subtle Punchy look (rich contrast + saturation without crushing blacks) */
    vec3 luma = vec3(dot(val, vec3(0.2126, 0.7152, 0.0722)));
    val = pow(max(val, vec3(0.0)), vec3(1.12));
    val = luma + 1.18 * (val - luma);
    return clamp(val, 0.0, 1.0);
}

void main() {
    ivec2 px = ivec2(gl_FragCoord.xy);
    vec4 gnorm = texelFetch(u_GNormal, px, 0);
    if (gnorm.w < 0.5) discard;

    vec4 galb = texelFetch(u_GAlbedo, px, 0);
    vec4 grel = texelFetch(u_GRelPos, px, 0);
    vec4 lcur = texelFetch(u_LightTex, px, 0);

    vec3 center_alb_lin = pow(max(galb.rgb, vec3(0.0)), vec3(2.2));
    vec3 hdr_rgb = lcur.rgb;

    if (lcur.a < 0.5) {
        /* Albedo-demodulated 8-neighbor reconstruction: preserves 100% native pixel-art texture sharpness */
        vec3 N = normalize(gnorm.xyz * 2.0 - 1.0);
        ivec2 sz = textureSize(u_LightTex, 0);
        vec3 sum_irr = vec3(0.0);
        float sum_w = 0.0;
        vec3 fallback_hdr = center_alb_lin * u_AmbientFrame.xyz * galb.a;
        float best_d2 = 1e9;

        for (int i = 0; i < 8; ++i) {
            ivec2 np = clamp(px + OFF[i], ivec2(0), sz - ivec2(1));
            vec4 nl = texelFetch(u_LightTex, np, 0);
            if (nl.a < 0.5) continue;
            vec4 nn = texelFetch(u_GNormal, np, 0);
            if (nn.w < 0.5) continue;
            vec3 N2 = normalize(nn.xyz * 2.0 - 1.0);
            vec3 dp = texelFetch(u_GRelPos, np, 0).xyz - grel.xyz;
            float d2 = dot(dp, dp);
            vec3 nalb = max(pow(max(texelFetch(u_GAlbedo, np, 0).rgb, vec3(0.0)), vec3(2.2)), vec3(0.025));
            vec3 n_irr = nl.rgb / nalb;
            if (d2 < best_d2) {
                best_d2 = d2;
                fallback_hdr = n_irr * center_alb_lin;
            }
            if (dot(N, N2) > 0.90 && d2 < 2.25) {
                float w = (i < 4) ? 1.0 : 0.707;
                sum_irr += n_irr * w;
                sum_w += w;
            }
        }
        hdr_rgb = (sum_w > 0.0) ? ((sum_irr / sum_w) * center_alb_lin) : fallback_hdr;
    }

    /* Sample half-res Bloom + apply GPU Auto-Exposure */
    vec2 screen_uv = gl_FragCoord.xy / vec2(textureSize(u_LightTex, 0));
    vec3 bloom = texture(u_BloomTex, screen_uv).rgb;
    float exp_val = (g_exposure > 0.01 && g_exposure < 10.0) ? g_exposure : 1.0;

    vec3 hdr_total = (hdr_rgb + bloom * 0.075) * exp_val;
    /* agx_tonemap_punchy() already outputs display-encoded sRGB for our UNORM swapchain */
    vec3 mapped_srgb = agx_tonemap_punchy(hdr_total);

    float cam_dist = length(grel.xyz);
    float fog_end = u_FogColorEnd.w;
    float fog_f = clamp((cam_dist - fog_end * 0.55) / max(fog_end * 0.45, 1.0), 0.0, 1.0);
    FragColor = vec4(mix(mapped_srgb, u_FogColorEnd.rgb, fog_f), 1.0);
}
