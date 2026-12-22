#version 450

layout(location = 0) out vec2 outNdc;

void main() {
    // Fullscreen triangle covering [-1, 1] x [-1, 1] without any vertex buffer
    vec2 pos = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    outNdc = pos * 2.0 - 1.0;
    gl_Position = vec4(outNdc, 0.9999, 1.0);
}
