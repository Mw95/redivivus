#version 450
// One triangle over the whole target (vertices 0, 1, 2), and its texture coordinates: (0, 0) at
// the target's top left. SDL's GPU API has normalised device y pointing up on every back end.
layout(location = 0) out vec2 vUV;

void main() {
    vec2 tCorner = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    vUV = vec2(tCorner.x, 1.0 - tCorner.y);
    gl_Position = vec4(tCorner * 2.0 - 1.0, 0.0, 1.0);
}
