#version 450
// Post-processing (gpuPresent.cpp, Win32Posix_Post): the window's picture, drawn again with the
// effects the player chose. Inside the picture's rectangle only: the bars around it stay black.
//   sharpen    an unsharp mask over the four neighbours (0: off, 1: strong)
//   scanlines  darker between the game's rows, as a CRT's beam (0 off to 1 black)
//   mask       an aperture grille: each window pixel column favours red, green or blue
//   vignette   darker toward the corners
//   grade      gamma, then contrast about mid grey, brightness, then saturation
//
// SDL's fragment binding sets: 2 the samplers, 3 the uniform buffers.
layout(set = 3, binding = 0) uniform Params {
    vec4 uView;     // the picture's x, y, width and height in the target
    vec4 uFrame;    // the game frame's width and height, the target's width and height
    vec4 uEffects;  // sharpen, scanlines, mask, vignette
    vec4 uGrade;    // brightness, contrast, saturation, gamma
};
layout(set = 2, binding = 0) uniform sampler2D uPicture;  // the composite, the target's size
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 oColor;

vec3 At(ivec2 p) {
    return texelFetch(uPicture, clamp(p, ivec2(0), ivec2(uFrame.zw) - 1), 0).rgb;
}

void main() {
    ivec2 tPixel = ivec2(gl_FragCoord.xy);
    vec3 c = At(tPixel);
    vec2 tIn = (gl_FragCoord.xy - uView.xy) / uView.zw;  // 0 to 1 across the picture
    if (tIn.x < 0.0 || tIn.y < 0.0 || tIn.x >= 1.0 || tIn.y >= 1.0) {
        oColor = vec4(c, 1.0);
        return;
    }
    if (uEffects.x > 0.0) {
        // One game pixel apart: the neighbours of a scaled picture are its own copies otherwise.
        ivec2 d = max(ivec2(uView.zw / uFrame.xy), ivec2(1));
        vec3 n = At(tPixel + ivec2(d.x, 0)) + At(tPixel - ivec2(d.x, 0)) + At(tPixel + ivec2(0, d.y)) +
                 At(tPixel - ivec2(0, d.y));
        c += uEffects.x * (c - 0.25 * n);
    }
    c = pow(clamp(c, 0.0, 1.0), vec3(1.0 / uGrade.w));
    c = (c - 0.5) * uGrade.y + 0.5 + uGrade.x;
    c = mix(vec3(dot(c, vec3(0.2126, 0.7152, 0.0722))), c, uGrade.z);
    if (uEffects.y > 0.0) {
        float fRow = fract(tIn.y * uFrame.y);
        c *= 1.0 - uEffects.y * (1.0 - sin(fRow * 3.14159265));
    }
    if (uEffects.z > 0.0) {
        vec3 tGrille = vec3(0.65);
        tGrille[tPixel.x % 3] = 1.35;
        c *= mix(vec3(1.0), tGrille, uEffects.z);
    }
    if (uEffects.w > 0.0) {
        vec2 tFromCentre = tIn - 0.5;
        c *= clamp(1.0 - uEffects.w * 2.0 * dot(tFromCentre, tFromCentre), 0.0, 1.0);
    }
    oColor = vec4(clamp(c, 0.0, 1.0), 1.0);
}
