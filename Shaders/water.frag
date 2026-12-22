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
    vec4 skyHorizon;
} ubo;

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;

layout(location = 0) out vec4 outColor;

float Hash21(vec2 p) {
    p = fract(p * vec2(127.1, 311.7));
    p += dot(p, p + 34.5);
    return fract(p.x * p.y);
}

float ValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(Hash21(i), Hash21(i + vec2(1, 0)), u.x),
               mix(Hash21(i + vec2(0, 1)), Hash21(i + vec2(1, 1)), u.x), u.y);
}

vec3 AcesToneMap(vec3 x) {
    x *= 1.12;
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
    float t = ubo.cameraPos.w;
    float dist = length(ubo.cameraPos.xyz - inWorldPos);
    // Smoothly attenuate fine ripple frequency with distance to eliminate moire zebra stripes!
    float detailFade = 1.0 - smoothstep(45.0, 210.0, dist);
    float chop = clamp(ubo.skyHorizon.w, 0.25, 1.25);

    vec2 p1 = inWorldPos.xz * 0.18 + vec2(t * 0.32, t * 0.18);
    vec2 p2 = inWorldPos.xz * 0.34 - vec2(t * 0.24, -t * 0.29);
    float e = 0.22;
    float h0 = ValueNoise(p1) * 0.65 + ValueNoise(p2) * 0.35;
    float hx = ValueNoise(p1 + vec2(e, 0)) * 0.65 + ValueNoise(p2 + vec2(e, 0)) * 0.35;
    float hz = ValueNoise(p1 + vec2(0, e)) * 0.65 + ValueNoise(p2 + vec2(0, e)) * 0.35;

    float bumpStr = 0.95 * chop * (0.25 + 0.75 * detailFade);
    vec3 N = normalize(vec3((h0 - hx) * bumpStr, 1.0, (h0 - hz) * bumpStr));
    vec3 V = normalize(ubo.cameraPos.xyz - inWorldPos);
    vec3 L = normalize(ubo.sunDir.xyz);
    vec3 H = normalize(V + L);

    float fresnel = 0.04 + 0.96 * pow(clamp(1.0 - max(dot(N, V), 0.0), 0.0, 1.0), 4.5);
    float shoreDist = length(inWorldPos.xz);
    vec3 shallowCol = vec3(0.018, 0.28, 0.34);
    vec3 deepCol = vec3(0.008, 0.075, 0.18);
    vec3 baseWater = mix(shallowCol, deepCol, smoothstep(130.0, 235.0, shoreDist));

    vec3 reflDir = reflect(-V, N);
    vec3 skyRefl = mix(ubo.skyHorizon.rgb, ubo.skyZenith.rgb, clamp(reflDir.y * 0.75 + 0.15, 0.0, 1.0));
    float spec = pow(max(dot(N, H), 0.0), 220.0) * 5.2;

    vec3 color = mix(baseWater, skyRefl, fresnel * 0.88) + ubo.sunColor.rgb * spec;
    // Subtle shimmering whitecap noise near high ripples
    float foam = smoothstep(0.76, 0.92, h0) * detailFade * 0.32 * chop;
    color = mix(color, vec3(0.82, 0.90, 0.96), foam);

    float fogFactor = 1.0 - exp(-pow(max(0.0, dist - 55.0) * ubo.sunDir.w, 1.45));
    color = mix(color, ubo.skyHorizon.rgb * 0.86, clamp(fogFactor, 0.0, 0.80));

    int flags = int(ubo.sunColor.w + 0.5);
    if ((flags & 4) != 0) color = AcesToneMap(color);
    else color = clamp(color, 0.0, 1.0);
    if ((flags & 8) == 0) color = pow(color, vec3(1.0 / 2.2));
    outColor = vec4(color, mix(0.78, 0.96, fresnel));
}
