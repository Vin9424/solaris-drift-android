#version 450

layout(set = 0, binding = 0) uniform GlobalUBO {
    mat4 view;
    mat4 proj;
    mat4 viewProj;
    vec4 cameraPos;      // xyz = eye pos, w = timeSec
    vec4 sunDir;         // xyz = normalized direction TO sun, w = fogDensity
    vec4 sunColor;       // rgb = sun radiance, w = qualityFlags (bit0=GGX, bit1=clouds, bit2=ACES, bit3=swapchainIsSRGB)
    vec4 camForward;     // xyz = forward, w = tanHalfFovY
    vec4 camRight;       // xyz = right, w = aspect
    vec4 camUp;          // xyz = up, w = preRotationRad
    vec4 skyZenith;      // rgb = zenith color
    vec4 skyHorizon;     // rgb = horizon color
} ubo;

layout(location = 0) in vec2 inNdc;
layout(location = 0) out vec4 outColor;

vec3 AcesToneMap(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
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
    float a = Hash21(i);
    float b = Hash21(i + vec2(1.0, 0.0));
    float c = Hash21(i + vec2(0.0, 1.0));
    float d = Hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

void main() {
    // Undo Android swapchain preTransform rotation so sky matches rotated 3D viewProj
    float ang = -ubo.camUp.w;
    float cs = cos(ang);
    float sn = sin(ang);
    vec2 ndc = vec2(cs * inNdc.x - sn * inNdc.y, sn * inNdc.x + cs * inNdc.y);

    // Flip Y because Vulkan NDC has +Y pointing down while world camUp points up
    float sx = ndc.x * ubo.camRight.w * ubo.camForward.w;
    float sy = -ndc.y * ubo.camForward.w;
    vec3 dir = normalize(ubo.camForward.xyz + ubo.camRight.xyz * sx + ubo.camUp.xyz * sy);

    float h = clamp(dir.y, 0.0, 1.0);
    vec3 sky = mix(ubo.skyHorizon.rgb, ubo.skyZenith.rgb, pow(h, 0.55));

    // Below horizon subtle atmospheric ground mist
    if (dir.y < 0.0) {
        sky = mix(ubo.skyHorizon.rgb, vec3(0.09, 0.11, 0.13), clamp(-dir.y * 5.0, 0.0, 1.0));
    }

    vec3 sunDir = normalize(ubo.sunDir.xyz);
    float sunDot = max(dot(dir, sunDir), 0.0);

    // Mie forward-scattering glow + crisp solar disc
    sky += ubo.sunColor.rgb * pow(sunDot, 12.0) * 0.22;
    sky += ubo.sunColor.rgb * smoothstep(0.9985, 0.9996, sunDot) * 2.4;

    int flags = int(ubo.sunColor.w + 0.5);
    bool enableClouds = (flags & 2) != 0;
    bool enableAces = (flags & 4) != 0;
    bool swapchainIsSrgb = (flags & 8) != 0;

    if (enableClouds && dir.y > 0.03) {
        vec2 uv = dir.xz / (dir.y + 0.18) * 1.45 + vec2(ubo.cameraPos.w * 0.014, ubo.cameraPos.w * 0.006);
        float n = ValueNoise(uv) * 0.6 + ValueNoise(uv * 2.3 + vec2(5.2, 1.3)) * 0.4;
        float cloud = smoothstep(0.54, 0.80, n) * smoothstep(0.03, 0.22, dir.y);
        vec3 cloudCol = mix(vec3(0.75, 0.79, 0.86), vec3(1.0, 0.96, 0.90), 0.4 + 0.6 * sunDot);
        sky = mix(sky, cloudCol, cloud * 0.55);
    }

    if (enableAces) {
        sky = AcesToneMap(sky);
    } else {
        sky = clamp(sky, 0.0, 1.0);
    }

    if (!swapchainIsSrgb) {
        sky = pow(sky, vec3(1.0 / 2.2));
    }

    outColor = vec4(sky, 1.0);
}
