// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: SMAA 1x pass 2: blending weights (Medium preset: 8 search steps, no diagonal or corner
// detection). Edge searches walk two pixels per bilinear fetch; the search texture turns the
// last fetch into the exact end; the area texture gives the coverage of the reconstructed line.
#version 450

layout (location = 0) in vec2 uv;
layout (location = 0) out vec4 weights_out;

layout (binding = 0) uniform sampler2D edges_tex;  // bilinear
layout (binding = 1) uniform sampler2D area_tex;   // bilinear
layout (binding = 2) uniform sampler2D search_tex; // point

layout (push_constant) uniform params {
    vec4 rt;
    uint linear_input;
} p;

const float max_search_steps = 8.0;
const vec2 areatex_pixel_size = 1.0 / vec2(160.0, 560.0);
const float areatex_subtex_size = 1.0 / 7.0;
const float areatex_max_distance = 16.0;
const vec2 searchtex_size = vec2(66.0, 33.0);
const vec2 searchtex_packed_size = vec2(64.0, 16.0);

float SearchLength(vec2 e, float offset) {
    // The texture is flipped vertically, left and right cases each take half of it.
    vec2 scale = searchtex_size * vec2(0.5, -1.0);
    vec2 bias = searchtex_size * vec2(offset, 1.0);
    scale += vec2(-1.0, 1.0);
    bias += vec2(0.5, -0.5);
    scale /= searchtex_packed_size;
    bias /= searchtex_packed_size;
    return textureLod(search_tex, scale * e + bias, 0.0).r;
}

float SearchXLeft(vec2 coord, float end) {
    vec2 e = vec2(0.0, 1.0);
    while (coord.x > end && e.g > 0.8281 && e.r == 0.0) {
        e = textureLod(edges_tex, coord, 0.0).rg;
        coord -= vec2(2.0, 0.0) * p.rt.xy;
    }
    const float offset = -(255.0 / 127.0) * SearchLength(e, 0.0) + 3.25;
    return p.rt.x * offset + coord.x;
}

float SearchXRight(vec2 coord, float end) {
    vec2 e = vec2(0.0, 1.0);
    while (coord.x < end && e.g > 0.8281 && e.r == 0.0) {
        e = textureLod(edges_tex, coord, 0.0).rg;
        coord += vec2(2.0, 0.0) * p.rt.xy;
    }
    const float offset = -(255.0 / 127.0) * SearchLength(e, 0.5) + 3.25;
    return -p.rt.x * offset + coord.x;
}

float SearchYUp(vec2 coord, float end) {
    vec2 e = vec2(1.0, 0.0);
    while (coord.y > end && e.r > 0.8281 && e.g == 0.0) {
        e = textureLod(edges_tex, coord, 0.0).rg;
        coord -= vec2(0.0, 2.0) * p.rt.xy;
    }
    const float offset = -(255.0 / 127.0) * SearchLength(e.gr, 0.0) + 3.25;
    return p.rt.y * offset + coord.y;
}

float SearchYDown(vec2 coord, float end) {
    vec2 e = vec2(1.0, 0.0);
    while (coord.y < end && e.r > 0.8281 && e.g == 0.0) {
        e = textureLod(edges_tex, coord, 0.0).rg;
        coord += vec2(0.0, 2.0) * p.rt.xy;
    }
    const float offset = -(255.0 / 127.0) * SearchLength(e.gr, 0.5) + 3.25;
    return -p.rt.y * offset + coord.y;
}

vec2 Area(vec2 dist, float e1, float e2) {
    // Rounding prevents precision errors of bilinear filtering.
    vec2 coord = areatex_max_distance * round(4.0 * vec2(e1, e2)) + dist;
    coord = areatex_pixel_size * coord + 0.5 * areatex_pixel_size;
    // Subpixel offset 0 (SMAA 1x): the first subtexture.
    return textureLod(area_tex, coord, 0.0).rg;
}

void main() {
    const vec2 pixcoord = uv * p.rt.zw;
    const vec4 offset0 = uv.xyxy + p.rt.xyxy * vec4(-0.25, -0.125, 1.25, -0.125);
    const vec4 offset1 = uv.xyxy + p.rt.xyxy * vec4(-0.125, -0.25, -0.125, 1.25);
    const vec4 offset2 = vec4(offset0.xz, offset1.yw) +
                         p.rt.xxyy * vec4(-2.0, 2.0, -2.0, 2.0) * max_search_steps;

    vec4 weights = vec4(0.0);
    const vec2 e = textureLod(edges_tex, uv, 0.0).rg;
    if (e.g > 0.0) { // edge at north
        vec3 coords;
        coords.x = SearchXLeft(offset0.xy, offset2.x);
        coords.y = offset1.y;
        vec2 d;
        d.x = coords.x;
        // Crossing edges, two at a time through the bilinear fetch at -0.25.
        const float e1 = textureLod(edges_tex, coords.xy, 0.0).r;
        coords.z = SearchXRight(offset0.zw, offset2.y);
        d.y = coords.z;
        d = abs(round(p.rt.zz * d - pixcoord.xx));
        const float e2 = textureLodOffset(edges_tex, coords.zy, 0.0, ivec2(1, 0)).r;
        weights.rg = Area(sqrt(d), e1, e2);
    }
    if (e.r > 0.0) { // edge at west
        vec3 coords;
        coords.y = SearchYUp(offset1.xy, offset2.z);
        coords.x = offset0.x;
        vec2 d;
        d.x = coords.y;
        const float e1 = textureLod(edges_tex, coords.xy, 0.0).g;
        coords.z = SearchYDown(offset1.zw, offset2.w);
        d.y = coords.z;
        d = abs(round(p.rt.ww * d - pixcoord.yy));
        const float e2 = textureLodOffset(edges_tex, coords.xz, 0.0, ivec2(0, 1)).g;
        weights.ba = Area(sqrt(d), e1, e2);
    }
    weights_out = weights;
}
