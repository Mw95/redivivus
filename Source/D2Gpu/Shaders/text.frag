#version 450
// HD text (gpuText.cpp): a glyph's coverage from the atlas, in its palette colour, premultiplied.
// Hidden outside the glyph's clip, and where a command recorded after the glyph drew the frame's
// pixel underneath (uWriter, from composite.comp): what the game drew over its text stays over it.
//
// SDL's fragment binding sets: 2 the samplers then the storage buffers, 3 the uniform buffers.
layout(set = 3, binding = 0) uniform Params {
    vec4 uView;   // the frame's top left in the target, and the target's pixels per frame pixel
    vec4 uFrame;  // the frame's width and height
};
layout(set = 2, binding = 0) uniform sampler2D uAtlas;    // coverage
layout(set = 2, binding = 1) uniform sampler2D uPalette;  // 256 x 1 colours
layout(std430, set = 2, binding = 2) readonly buffer Writer { uint uWriter[]; };
layout(location = 0) in vec2 vUV;
layout(location = 1) flat in uvec4 vInfo;
layout(location = 2) flat in ivec4 vClip;
layout(location = 0) out vec4 oColor;

void main() {
    ivec2 tPixel = ivec2(floor((gl_FragCoord.xy - uView.xy) / uView.zw));
    if (tPixel.x < vClip.x || tPixel.y < vClip.y || tPixel.x >= vClip.z || tPixel.y >= vClip.w) {
        discard;
    }
    if (uWriter[uint(tPixel.y) * uint(uFrame.x) + uint(tPixel.x)] > vInfo.z) {
        discard;
    }
    float fAlpha = texture(uAtlas, vUV).r * uintBitsToFloat(vInfo.y);
    vec3 tColor = texelFetch(uPalette, ivec2(int(vInfo.x), 0), 0).rgb;
    oColor = vec4(tColor * fAlpha, fAlpha);
}
