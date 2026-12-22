#version 450

layout(push_constant) uniform HudPush {
    mat4 orthoProj;
} hud;

layout(location = 0) in vec2 inPos;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec4 inColor;

layout(location = 0) out vec2 outUv;
layout(location = 1) out vec4 outColor;

void main() {
    outUv = inUv;
    outColor = inColor;
    gl_Position = hud.orthoProj * vec4(inPos, 0.0, 1.0);
}
