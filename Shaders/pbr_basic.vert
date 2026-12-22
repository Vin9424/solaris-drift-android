#version 450

layout(set = 0, binding = 0) uniform GlobalUBO {
    mat4 view;
    mat4 proj;
    mat4 viewProj;
    vec4 cameraPos;
    vec4 sunDir;
    vec4 sunColor;
    vec4 camForward;
    vec4 camRight;
    vec4 camUp;
    vec4 skyZenith;
    vec4 skyHorizon;
} ubo;

layout(push_constant) uniform ObjectPush {
    mat4 model;
    vec4 baseColor;
    vec4 materialParams; // x=metallic, y=roughness, z=emissive, w=reserved
} obj;

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec4 inColor;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec2 outUv;
layout(location = 3) out vec4 outColor;

void main() {
    vec4 worldPos = obj.model * vec4(inPos, 1.0);
    outWorldPos = worldPos.xyz;
    // Note: uniform or gentle non-uniform scale; safe normal transform via mat3
    outNormal = normalize(mat3(obj.model) * inNormal);
    outUv = inUv;
    outColor = inColor * obj.baseColor;
    gl_Position = ubo.viewProj * worldPos;
}
