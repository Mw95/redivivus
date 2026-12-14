#version 450
// HD asset packs (gpuHd.cpp): a picture from the atlas over a frame D2 drew, times its light,
// premultiplied. Hidden outside its clip, and where a command recorded after it drew the frame's
// pixel underneath (uWriter, from composite.comp). The quads come from text.vert.
//
// SDL's fragment binding sets: 2 the samplers then the storage buffers, 3 the uniform buffers.
layout(set = 3, binding = 0) uniform Params {
    vec4 uView;   // the frame's top left in the target, and the target's pixels per frame pixel
    vec4 uFrame;  // the frame's width and height
};
layout(set = 2, binding = 0) uniform sampler2D uAtlas;  // straight alpha
layout(std430, set = 2, binding = 1) readonly buffer Writer { uint uWriter[]; };
layout(location = 0) in vec2 vUV;
layout(location = 1) flat in uvec4 vInfo;  // tint 0x00BBGGRR, alpha (float bits), commands before it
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
    vec4 c = texture(uAtlas, vUV);
    float fAlpha = c.a * uintBitsToFloat(vInfo.y);
    oColor = vec4(c.rgb * unpackUnorm4x8(vInfo.x).rgb * fAlpha, fAlpha);
}
