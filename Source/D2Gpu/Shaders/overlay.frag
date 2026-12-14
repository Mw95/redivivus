#version 450
// A picture over the target, premultiplied by its alpha (the touch buttons).
layout(set = 2, binding = 0) uniform sampler2D uPicture;
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 oColor;

void main() {
    oColor = texture(uPicture, vUV);
}
