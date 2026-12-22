#version 450

layout(set = 0, binding = 0) uniform GlobalUBO {
    mat4 view;
    mat4 proj;
    mat4 viewProj;
    mat4 lightViewProj;
    vec4 cameraPos;
    vec4 sunDir;
    vec4 sunColor;
    vec4 camForward;
    vec4 camRight;
    vec4 camUp;
    vec4 skyZenith;
    vec4 skyHorizon;     // w = waveChoppiness
} ubo;

layout(push_constant) uniform WaterPush {
    mat4 model;
    vec4 baseColor;
    vec4 materialParams;
} obj;

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec4 inColor;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec2 outUv;

void main() {
    float t = ubo.cameraPos.w;
    float chop = clamp(ubo.skyHorizon.w, 0.2, 1.3);
    vec4 wp = obj.model * vec4(inPos, 1.0);

    float w1 = sin(wp.x * 0.055 + wp.z * 0.032 + t * 1.15) * 0.22 * chop;
    float w2 = cos(wp.z * 0.072 - wp.x * 0.041 - t * 0.92) * 0.16 * chop;
    wp.y += (w1 + w2);

    outWorldPos = wp.xyz;
    outNormal = vec3(0.0, 1.0, 0.0);
    outUv = wp.xz;
    gl_Position = ubo.viewProj * wp;
}
