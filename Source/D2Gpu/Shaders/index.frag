#version 450
// The game's 8-bit frame through its palette, into a target nMultiple times the frame's size
// (whole blocks of one game pixel each). Both textures are read texel by texel, never filtered.
layout(set = 2, binding = 0) uniform sampler2D uIndex;    // R8: the palette index of each pixel
layout(set = 2, binding = 1) uniform sampler2D uPalette;  // 256 x 1 colours
layout(set = 3, binding = 0) uniform Params {
    vec4 uMultiple;  // x: the whole multiple of the target over the frame
};
layout(location = 0) out vec4 oColor;

void main() {
    ivec2 tPixel = ivec2(floor(gl_FragCoord.xy / uMultiple.x));
    int nIndex = int(texelFetch(uIndex, tPixel, 0).r * 255.0 + 0.5);
    oColor = vec4(texelFetch(uPalette, ivec2(nIndex, 0), 0).rgb, 1.0);
}
