#version 450
// index.frag for a frame the GPU composited (composite.comp): the indices come from the frame
// buffer, one a word, not from a texture. The palette is read texel by texel, never filtered.
//
// SDL's fragment binding sets: 2 the samplers then the storage buffers, 3 the uniform buffers.
// The uniform block is declared first so that spirv-cross gives Metal the buffer order SDL expects
// (uniform buffers, then storage buffers).
layout(set = 3, binding = 0) uniform Params {
    vec4 uMultiple;  // x: the whole multiple of the target over the frame; y: the frame's width
};
layout(set = 2, binding = 0) uniform sampler2D uPalette;  // 256 x 1 colours
layout(std430, set = 2, binding = 1) readonly buffer Frame { uint uFrame[]; };
layout(location = 0) out vec4 oColor;

void main() {
    ivec2 tPixel = ivec2(floor(gl_FragCoord.xy / uMultiple.x));
    uint nIndex = uFrame[uint(tPixel.y) * uint(uMultiple.y) + uint(tPixel.x)] & 0xFFu;
    oColor = vec4(texelFetch(uPalette, ivec2(int(nIndex), 0), 0).rgb, 1.0);
}
