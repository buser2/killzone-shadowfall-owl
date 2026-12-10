// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#version 450

layout (location = 0) in vec2 uv;
layout (location = 0) out vec4 color;

layout (binding = 0) uniform sampler2D texSampler;
// gow3 (hdr 2): the same picture before the game drew its HUD (bound to texSampler when absent)
layout (binding = 1) uniform sampler2D hudlessSampler;

layout (push_constant) uniform settings {
    float gamma;
    uint hdr; // 0 SDR, 1 the guest's own HDR (passed through), 2 gow3: SDR expanded to HDR10
    bool srgb_input;
    float paper_white; // nits of SDR white (hdr 2)
    float peak;        // nits the brightest SDR values are stretched to (hdr 2)
    uint hud_split;    // gow3 (hdr 2): boost only where the picture equals the HUD-free one
} pp;

const float cutoff = 0.0031308, a = 1.055, b = 0.055, d = 12.92;
vec3 gamma(vec3 rgb) {
    return mix(
        a * pow(rgb, vec3(1.0 / (2.4 + 1.0 - pp.gamma))) - b,
        d * rgb / pp.gamma,
        lessThan(rgb, vec3(cutoff))
    );
}

// Exact inverse of gamma() at unit gamma, for buffers that are sRGB encoded but must be sampled
// through a UNORM view because Vulkan has no sRGB variant of the 10-bit format.
vec3 degamma(vec3 rgb) {
    return mix(
        pow(max(rgb + b, 0.0) / a, vec3(2.4)),
        rgb / d,
        lessThan(rgb, vec3(d * cutoff))
    );
}

// gow3: SDR expanded to HDR10. The picture is decoded with a 2.2 power curve (as an SDR monitor
// shows it; the sRGB curve Windows uses for SDR apps in HDR lifts the blacks). Linear BT.709
// 0..1 -> nits: SDR white at paper_white; with peak above paper_white (highlight boost) the top
// quarter (by the brightest channel, so hues stay) bends smoothly up to peak (same slope at
// the knee, peak at 1). Then BT.2020 primaries and the PQ curve (SMPTE ST 2084).
const mat3 bt709_to_bt2020 = mat3(0.6274, 0.0691, 0.0164,
                                  0.3293, 0.9195, 0.0880,
                                  0.0433, 0.0114, 0.8956);
vec3 expand_nits(vec3 lin, float peak) {
    const float knee = 0.75;
    const float m = max(max(lin.r, lin.g), lin.b);
    if (m <= 0.0) {
        return vec3(0.0);
    }
    float nits = pp.paper_white * m;
    if (m > knee) {
        const float t = (min(m, 1.0) - knee) / (1.0 - knee);
        nits += max(peak - pp.paper_white, 0.0) * t * t;
    }
    return lin * (nits / m);
}
vec3 pq_encode(vec3 nits) {
    const float m1 = 0.1593017578125, m2 = 78.84375;
    const float c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
    const vec3 y = pow(clamp(nits / 10000.0, 0.0, 1.0), vec3(m1));
    return pow((c1 + c2 * y) / (1.0 + c3 * y), vec3(m2));
}

void main() {
    vec4 color_linear = texture(texSampler, uv);
    if (pp.hdr == 2u) {
        // HUD pixels (they differ from the HUD-free picture) stay at paper white: the boost is
        // for the scene's highlights, not the game's white text.
        float peak = pp.peak;
        if (pp.hud_split != 0u) {
            const vec3 diff = abs(color_linear.rgb - texture(hudlessSampler, uv).rgb);
            const float hud = smoothstep(6.0 / 255.0, 16.0 / 255.0, max(max(diff.r, diff.g), diff.b));
            peak = mix(pp.peak, pp.paper_white, hud);
        }
        if (pp.srgb_input) color_linear.rgb = degamma(color_linear.rgb);
        // Back to the encoded value (unit gamma), then the 2.2 power curve.
        const vec3 lin = clamp(color_linear.rgb, 0.0, 1.0);
        const vec3 encoded = mix(a * pow(lin, vec3(1.0 / 2.4)) - b, d * lin, lessThan(lin, vec3(cutoff)));
        color_linear.rgb = pow(max(encoded, vec3(0.0)), vec3(2.2));
        const vec3 nits = bt709_to_bt2020 * expand_nits(max(color_linear.rgb, vec3(0.0)), peak);
        color = vec4(pq_encode(max(nits, vec3(0.0))), color_linear.a);
    } else if (pp.hdr != 0u) {
        color = color_linear;
    } else {
        if (pp.srgb_input) color_linear.rgb = degamma(color_linear.rgb);
        color = vec4(gamma(color_linear.rgb), color_linear.a);
    }
}
