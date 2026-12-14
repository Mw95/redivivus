#version 450
// HD text (gpuText.cpp): each glyph a quad of two triangles, vertices 6 * glyph + 0..5, placed in
// the target's pixels from the glyph list (no vertex buffer).
//
// SDL's vertex binding sets: 0 the samplers, storage textures and storage buffers, 1 the uniform
// buffers. The uniform block is declared first so that spirv-cross gives Metal the buffer order
// SDL expects (uniform buffers, then storage buffers).
layout(set = 1, binding = 0) uniform Params {
    vec4 uTarget;  // the target's width and height in pixels
};
struct Glyph {
    vec4 tRect;   // x0, y0, x1, y1 in the target's pixels
    vec4 tUV;     // u0, v0, u1, v1 in the atlas
    uvec4 tInfo;  // palette index, alpha (float bits), the commands drawn before it, 0
    ivec4 tClip;  // x0, y0, x1, y1 in the frame's pixels, end exclusive
};
layout(std430, set = 0, binding = 0) readonly buffer Glyphs { Glyph uGlyphs[]; };
layout(location = 0) out vec2 vUV;
layout(location = 1) flat out uvec4 vInfo;
layout(location = 2) flat out ivec4 vClip;

void main() {
    Glyph g = uGlyphs[gl_VertexIndex / 6];
    int i = gl_VertexIndex % 6;
    vec2 tCorner = vec2((i == 1 || i == 2 || i == 4) ? 1.0 : 0.0, (i == 2 || i == 4 || i == 5) ? 1.0 : 0.0);
    vec2 tPos = mix(g.tRect.xy, g.tRect.zw, tCorner);
    vUV = mix(g.tUV.xy, g.tUV.zw, tCorner);
    vInfo = g.tInfo;
    vClip = g.tClip;
    gl_Position = vec4(tPos.x / uTarget.x * 2.0 - 1.0, 1.0 - tPos.y / uTarget.y * 2.0, 0.0, 1.0);
}
