#version 450

layout(set = 0, binding = 0) uniform GlobalUBO {
    mat4 view;
    mat4 proj;
    mat4 viewProj;
    vec4 cameraPos;      // xyz = eye pos, w = timeSec
    vec4 sunDir;         // xyz = dir TO sun, w = fogDensity
    vec4 sunColor;       // rgb = sun radiance, w = flags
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
    float chop = max(0.15, ubo.skyHorizon.w);
    vec4 wp = obj.model * vec4(inPos, 1.0);

    // Layered directional ocean swells
    float w1 = sin(wp.x * 0.08 + t * 1.45) * 0.24 * chop;
    float w2 = cos(wp.z * 0.11 - t * 1.15) * 0.18 * chop;
    float w3 = sin((wp.x + wp.z) * 0.17 + t * 2.1) * 0.10 * chop;
    wp.y += (w1 + w2 + w3);

    // Analytical wave normal
    float dx = cos(wp.x * 0.08 + t * 1.45) * 0.08 * 0.24 * chop +
               cos((wp.x + wp.z) * 0.17 + t * 2.1) * 0.17 * 0.10 * chop;
    float dz = -sin(wp.z * 0.11 - t * 1.15) * 0.11 * 0.18 * chop +
               cos((wp.x + wp.z) * 0.17 + t * 2.1) * 0.17 * 0.10 * chop;

    outWorldPos = wp.xyz;
    outNormal = normalize(vec3(-dx * 2.6, 1.0, -dz * 2.6));
    outUv = wp.xz * 0.06;
    gl_Position = ubo.viewProj * wp;
}
