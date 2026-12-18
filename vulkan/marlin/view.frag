#version 450
#extension GL_EXT_multiview : require
layout(location = 0) out vec4 color;
void main() {
    uvec2 square = uvec2(gl_FragCoord.xy) >> 5u;
    float green = float((square.x ^ square.y) & 1u);
    color = vec4(gl_ViewIndex == 0 ? 1.0 : 0.0, green, gl_ViewIndex == 1 ? 1.0 : 0.0, 1.0);
}
