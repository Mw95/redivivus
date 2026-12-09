#version 450
// The GPU renderer's one vertex shader: each instance is a screen rectangle (two triangles, six
// vertices), read from the instance buffer; everything the fragment shader needs is passed flat.
// Keep the record in step with GpuInstance in GpuRenderer.cpp.

struct Instance {
    ivec4 rect;  // x0, y0, x1, y1: the pixels drawn, already clipped
    ivec4 src;   // the screen position of texel (0, 0); its atlas position
    ivec4 shape; // width, height, kind, flags
    ivec4 lut;   // L2 table row, L1 table row (-1: none), alpha in 1/256, solid colour index
    ivec4 light; // the light ramp: A0, dA, B0, dB (or the flat level in x)
};

layout(std430, set = 0, binding = 0) readonly buffer Instances {
    Instance aInst[];
};

layout(set = 1, binding = 0) uniform Params {
    ivec4 base;   // x: the batch's first instance
    vec4 screen;  // xy: the target size in pixels
};

layout(location = 0) flat out ivec4 vSrc;
layout(location = 1) flat out ivec4 vShape;
layout(location = 2) flat out ivec4 vLut;
layout(location = 3) flat out ivec4 vLight;

void main() {
    Instance I = aInst[gl_InstanceIndex + base.x];
    int v = gl_VertexIndex;
    bool bRight = v == 1 || v == 2 || v == 4;
    bool bBottom = v == 2 || v == 4 || v == 5;
    vec2 p = vec2(bRight ? I.rect.z : I.rect.x, bBottom ? I.rect.w : I.rect.y);
    gl_Position = vec4(p.x / screen.x * 2.0 - 1.0, 1.0 - p.y / screen.y * 2.0, 0.0, 1.0);
    vSrc = I.src;
    vShape = I.shape;
    vLut = I.lut;
    vLight = I.light;
}
