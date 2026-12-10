// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: SMAA 1x pass 3: neighborhood blending with the weights of pass 2.
#version 450

layout (location = 0) in vec2 uv;
layout (location = 0) out vec4 color_out;

layout (binding = 0) uniform sampler2D color_tex; // bilinear
layout (binding = 1) uniform sampler2D blend_tex; // bilinear

layout (push_constant) uniform params {
    vec4 rt;
    uint linear_input;
} p;

void main() {
    const vec4 offset = uv.xyxy + p.rt.xyxy * vec4(1.0, 0.0, 0.0, 1.0);
    vec4 a;
    a.x = textureLod(blend_tex, offset.xy, 0.0).a; // right
    a.y = textureLod(blend_tex, offset.zw, 0.0).g; // bottom
    a.wz = textureLod(blend_tex, uv, 0.0).xz;      // top, left
    if (dot(a, vec4(1.0)) < 1e-5) {
        color_out = textureLod(color_tex, uv, 0.0);
        return;
    }
    const bool horizontal = max(a.x, a.z) > max(a.y, a.w);
    const vec4 blending_offset = horizontal ? vec4(a.x, 0.0, a.z, 0.0) : vec4(0.0, a.y, 0.0, a.w);
    vec2 blending_weight = horizontal ? a.xz : a.yw;
    blending_weight /= dot(blending_weight, vec2(1.0));
    const vec4 blending_coord = uv.xyxy + blending_offset * vec4(p.rt.xy, -p.rt.xy);
    color_out = blending_weight.x * textureLod(color_tex, blending_coord.xy, 0.0) +
                blending_weight.y * textureLod(color_tex, blending_coord.zw, 0.0);
}
