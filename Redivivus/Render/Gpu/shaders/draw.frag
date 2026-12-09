#version 450
// The GPU renderer's one fragment shader. It finds the texel each pixel shows by whole-pixel
// arithmetic on the fragment's position (so nothing is filtered or rounded), takes the colour
// index from the atlas, passes it through the palette tables as D2gfx's software blitters do
// (remap, then light level or gamma), and looks the colour up in the palette. Blending with what
// is already drawn is the pipeline's: RGB, not the 8-bit blend tables.

layout(set = 2, binding = 0) uniform usampler2D uAtlas;   // R index, G covered, B light column
layout(set = 2, binding = 1) uniform usampler2D uTables;  // 256 wide, one table (or remap) a row
layout(set = 2, binding = 2) uniform sampler2D uPalette;  // 256x1

layout(location = 0) flat in ivec4 vSrc;
layout(location = 1) flat in ivec4 vShape;
layout(location = 2) flat in ivec4 vLut;
layout(location = 3) flat in ivec4 vLight;

layout(location = 0) out vec4 oColor;

// Keep in step with GpuRenderer.cpp.
const int KIND_SOLID = 0;
const int KIND_IMAGE = 1;  // texel = pixel - origin
const int KIND_SHADOW = 2; // every other row, each one pixel further left: CELCMP_DrawCelFrameCentered
const int LIGHT_MASK = 3;
const int LIGHT_FLAT = 1;  // the light table of level vLight.x
const int LIGHT_RAMP = 2;  // the level from D2gfx's line buffer, per row and column
const int COLUMN_FROM_ATLAS = 4;
const int SHIFT_SHIFT = 4;
const int LIGHT_BASE = 72; // the tile light levels' first row (kLightBase)

int Table(int nRow, int nIndex) {
    return int(texelFetch(uTables, ivec2(nIndex, nRow), 0).r);
}

// gpLineBufferTileArray[i][j][k] (D2GFX_InitializeLineBuffer): from level i to level j over 32 pixels.
int LineBuffer(int i, int j, int k) {
    int nStep = ((j - i) << 24) >> 5;
    int nValue = clamp((i << 24) + k * nStep, 0, 0x1f000000);
    return nValue >> 24;
}

void main() {
    ivec2 f = ivec2(gl_FragCoord.xy);
    int nKind = vShape.z;
    int nFlags = vShape.w;
    int nIndex = vLut.w;
    int nColumn = 0;
    int nRow = 0;
    if (nKind != KIND_SOLID) {
        ivec2 t;
        if (nKind == KIND_SHADOW) {
            int j = vSrc.y - f.y;
            t = ivec2(f.x - vSrc.x + j, vShape.y - 1 - 2 * j);
        } else {
            t = f - vSrc.xy;
        }
        if (t.x < 0 || t.y < 0 || t.x >= vShape.x || t.y >= vShape.y) {
            discard;
        }
        uvec4 a = texelFetch(uAtlas, vSrc.zw + t, 0);
        if (a.g == 0u) {
            discard;
        }
        if (nKind != KIND_SHADOW) {
            nIndex = int(a.r);
        }
        nColumn = (nFlags & COLUMN_FROM_ATLAS) != 0 ? int(a.b) : t.x;
        nRow = t.y;
    }
    if (vLut.x >= 0) {
        nIndex = Table(vLut.x, nIndex);
    }
    int nLight = nFlags & LIGHT_MASK;
    if (nLight == LIGHT_FLAT) {
        nIndex = Table(LIGHT_BASE + vLight.x, nIndex);
    } else if (nLight == LIGHT_RAMP) {
        int nShift = (nFlags >> SHIFT_SHIFT) & 15;
        int a = (vLight.x + nRow * vLight.y) >> nShift;
        int b = (vLight.z + nRow * vLight.w) >> nShift;
        nIndex = Table(LIGHT_BASE + LineBuffer(a, b, nColumn), nIndex);
    } else if (vLut.y >= 0) {
        nIndex = Table(vLut.y, nIndex);
    }
    oColor = vec4(texelFetch(uPalette, ivec2(nIndex, 0), 0).rgb, float(vLut.z) / 256.0);
}
