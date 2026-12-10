// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: SMAA 1x (Jimenez et al., "SMAA: Enhanced Subpixel Morphological Antialiasing", 2012),
// pass 1: luma edge detection with local contrast adaptation (Medium preset: threshold 0.1).
// Written for the port from the published algorithm; the area and search lookup textures are
// the reference ones (MIT, see smaa_textures.h).
#version 450

layout (location = 0) in vec2 uv;
layout (location = 0) out vec2 edges_out;

layout (binding = 0) uniform sampler2D color_tex;

layout (push_constant) uniform params {
    vec4 rt; // 1/width, 1/height, width, height
    uint linear_input; // the view decodes sRGB: back to gamma space for the luma test
} p;

float Luma(vec2 coord) {
    vec3 rgb = textureLod(color_tex, coord, 0.0).rgb;
    if (p.linear_input != 0u) {
        rgb = pow(max(rgb, vec3(0.0)), vec3(1.0 / 2.2));
    }
    return dot(rgb, vec3(0.2126, 0.7152, 0.0722));
}

void main() {
    const float threshold = 0.1;
    const float local_contrast_factor = 2.0;
    const vec4 offset0 = uv.xyxy + p.rt.xyxy * vec4(-1.0, 0.0, 0.0, -1.0);
    const vec4 offset1 = uv.xyxy + p.rt.xyxy * vec4(1.0, 0.0, 0.0, 1.0);
    const vec4 offset2 = uv.xyxy + p.rt.xyxy * vec4(-2.0, 0.0, 0.0, -2.0);

    const float l = Luma(uv);
    const float l_left = Luma(offset0.xy);
    const float l_top = Luma(offset0.zw);
    vec4 delta;
    delta.xy = abs(l - vec2(l_left, l_top));
    vec2 edges = step(vec2(threshold), delta.xy);
    if (dot(edges, vec2(1.0)) == 0.0) {
        discard;
    }
    const float l_right = Luma(offset1.xy);
    const float l_bottom = Luma(offset1.zw);
    delta.zw = abs(l - vec2(l_right, l_bottom));
    vec2 max_delta = max(delta.xy, delta.zw);
    const float l_left_left = Luma(offset2.xy);
    const float l_top_top = Luma(offset2.zw);
    delta.zw = abs(vec2(l_left, l_top) - vec2(l_left_left, l_top_top));
    max_delta = max(max_delta.xy, delta.zw);
    const float final_delta = max(max_delta.x, max_delta.y);
    edges *= step(final_delta, local_contrast_factor * delta.xy);
    edges_out = edges;
}
