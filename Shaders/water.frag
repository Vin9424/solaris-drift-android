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

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;

layout(location = 0) out vec4 outColor;

vec3 AcesToneMap(vec3 x) {
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
    float t = ubo.cameraPos.w;
    vec3 N = normalize(inNormal);
    // Fine animated ripple perturbation
    float r1 = sin(inWorldPos.x * 0.72 + t * 2.3 + sin(inWorldPos.z * 0.35));
    float r2 = cos(inWorldPos.z * 0.68 - t * 1.9 + cos(inWorldPos.x * 0.30));
    N = normalize(N + vec3(r1 * 0.045, 0.0, r2 * 0.045));

    vec3 V = normalize(ubo.cameraPos.xyz - inWorldPos);
    vec3 L = normalize(ubo.sunDir.xyz);
    vec3 H = normalize(V + L);

    float fresnel = 0.04 + 0.96 * pow(clamp(1.0 - max(dot(N, V), 0.0), 0.0, 1.0), 4.2);

    vec3 deepWater = vec3(0.02, 0.18, 0.28);
    vec3 shallowTurquoise = vec3(0.06, 0.44, 0.52);
    float distCenter = length(inWorldPos.xz);
    vec3 baseWater = mix(shallowTurquoise, deepWater, smoothstep(140.0, 250.0, distCenter));

    // Sky reflection
    vec3 reflDir = reflect(-V, N);
    vec3 skyRefl = mix(ubo.skyHorizon.rgb, ubo.skyZenith.rgb, clamp(reflDir.y * 0.7 + 0.2, 0.0, 1.0));

    // Sun specular glitter
    float spec = pow(max(dot(N, H), 0.0), 160.0) * 3.8;
    vec3 color = mix(baseWater, skyRefl, fresnel * 0.85) + ubo.sunColor.rgb * spec;

    // Subtle crest foam highlights
    float crest = smoothstep(0.18, 0.34, inWorldPos.y + 1.6 + r1 * 0.04);
    color = mix(color, vec3(0.82, 0.92, 0.96), crest * 0.35);

    // Distance atmospheric fog
    float dist = length(ubo.cameraPos.xyz - inWorldPos);
    float fogFactor = 1.0 - exp(-pow(dist * ubo.sunDir.w, 1.35));
    color = mix(color, ubo.skyHorizon.rgb * 0.92, clamp(fogFactor, 0.0, 0.95));

    int flags = int(ubo.sunColor.w + 0.5);
    if ((flags & 4) != 0) color = AcesToneMap(color);
    else color = clamp(color, 0.0, 1.0);
    if ((flags & 8) == 0) color = pow(color, vec3(1.0 / 2.2));

    float alpha = mix(0.76, 0.95, fresnel);
    outColor = vec4(color, alpha);
}
