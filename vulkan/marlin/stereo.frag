#version 450
layout(location = 0) flat in uint eye;
layout(location = 0) out vec4 color;

void main() {
    uvec2 square = uvec2(gl_FragCoord.xy) >> 5u;
    float green = float((square.x ^ square.y) & 1u);
    color = vec4(eye == 0u ? 1.0 : 0.0, green, eye == 1u ? 1.0 : 0.0, 1.0);
}
