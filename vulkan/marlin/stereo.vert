#version 450
#ifndef DUAL_PASS
#extension GL_EXT_multiview : require
#endif
layout(location = 0) flat out uint eye;

void main() {
    // Oversized triangle covers the entire layer without a diagonal edge.
    vec2 v = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    gl_Position = vec4(v * 2.0 - 1.0, 0.0, 1.0);
#ifdef DUAL_PASS
    eye = gl_InstanceIndex;
#else
    eye = gl_ViewIndex;
#endif
}
