#version 450

layout(set = 0, binding = 0) uniform GlobalUBO {
    mat4 view;
    mat4 proj;
    mat4 viewProj;
    mat4 lightViewProj;
    vec4 cameraPos;      // xyz = eye pos, w = timeSec
    vec4 sunDir;         // xyz = dir TO sun, w = fogDensity
    vec4 sunColor;       // rgb = sun radiance, w = flags
    vec4 camForward;     // xyz = forward, w = tanHalfFovY
    vec4 camRight;       // xyz = right, w = aspect
    vec4 camUp;          // xyz = up, w = preRotationRad
    vec4 skyZenith;      // rgb = zenith color (linear)
    vec4 skyHorizon;     // rgb = horizon color (linear)
} ubo;

layout(location = 0) in vec2 inNdc;
layout(location = 0) out vec4 outColor;

vec3 AcesToneMap(vec3 x) {
    x *= 1.12;
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

float Hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float ValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(Hash21(i), Hash21(i + vec2(1.0, 0.0)), u.x),
               mix(Hash21(i + vec2(0.0, 1.0)), Hash21(i + vec2(1.0, 1.0)), u.x), u.y);
}

void main() {
    float ang = -ubo.camUp.w;
    float cs = cos(ang), sn = sin(ang);
    vec2 ndc = vec2(cs * inNdc.x - sn * inNdc.y, sn * inNdc.x + cs * inNdc.y);
    float sx = ndc.x * ubo.camRight.w * ubo.camForward.w;
    float sy = -ndc.y * ubo.camForward.w;
    vec3 dir = normalize(ubo.camForward.xyz + ubo.camRight.xyz * sx + ubo.camUp.xyz * sy);

    float h = clamp(dir.y, 0.0, 1.0);
    vec3 sky = mix(ubo.skyHorizon.rgb, ubo.skyZenith.rgb, pow(h, 0.48));
    if (dir.y < 0.0) {
        sky = mix(ubo.skyHorizon.rgb, vec3(0.04, 0.11, 0.18), clamp(-dir.y * 6.0, 0.0, 1.0));
    }

    vec3 sunDir = normalize(ubo.sunDir.xyz);
    float sunDot = max(dot(dir, sunDir), 0.0);
    // Warm forward-scattered halo & crisp solar disc
    sky += ubo.sunColor.rgb * pow(sunDot, 16.0) * 0.16;
    sky += ubo.sunColor.rgb * smoothstep(0.9988, 0.9996, sunDot) * 2.8;

    int flags = int(ubo.sunColor.w + 0.5);
    if ((flags & 2) != 0 && dir.y > 0.025) {
        vec2 uv = dir.xz / (dir.y + 0.16) * 1.35 + vec2(ubo.cameraPos.w * 0.015, ubo.cameraPos.w * 0.007);
        float n = ValueNoise(uv) * 0.55 + ValueNoise(uv * 2.2 + vec2(4.1, 2.7)) * 0.30 + ValueNoise(uv * 4.5) * 0.15;
        float stormCov = smoothstep(0.65, 1.05, ubo.skyHorizon.w);
        float thresh = mix(0.56, 0.36, stormCov);
        float cloud = smoothstep(thresh, thresh + 0.24, n) * smoothstep(0.025, 0.20, dir.y);
        vec3 baseCloud = mix(vec3(0.95, 0.96, 1.0), vec3(0.24, 0.28, 0.34), stormCov);
        vec3 cloudCol = mix(baseCloud * 0.72, baseCloud * (0.95 + 0.35 * sunDot), smoothstep(0.45, 0.85, n));
        sky = mix(sky, cloudCol, cloud * mix(0.68, 0.88, stormCov));
    }

    if ((flags & 4) != 0) sky = AcesToneMap(sky);
    else sky = clamp(sky, 0.0, 1.0);
    if ((flags & 8) == 0) sky = pow(sky, vec3(1.0 / 2.2));
    outColor = vec4(sky, 1.0);
}
