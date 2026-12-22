#version 450

layout(set = 0, binding = 0) uniform GlobalUBO {
    mat4 view;
    mat4 proj;
    mat4 viewProj;
    mat4 lightViewProj;
    vec4 cameraPos;      // xyz = eye pos, w = timeSec
    vec4 sunDir;         // xyz = dir TO sun, w = fogDensity
    vec4 sunColor;       // rgb = sun radiance, w = flags
    vec4 camForward;
    vec4 camRight;
    vec4 camUp;
    vec4 skyZenith;
    vec4 skyHorizon;     // w = waveChoppiness (high when stormy = wet roads!)
} ubo;

layout(set = 0, binding = 1) uniform sampler2D shadowMap;

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec4 inColor;
layout(location = 4) in vec4 inShadowCoord;

layout(location = 0) out vec4 outColor;

const float WATER_LEVEL = -1.6;
const float RING_RADIUS = 92.0;
const float ROAD_HALF_W = 5.4;
const float SPOKE_HALF_W = 4.6;
const float PLAZA_RADIUS = 30.5;

float Hash21(vec2 p) {
    p = fract(p * vec2(234.34, 435.345));
    p += dot(p, p + 34.23);
    return fract(p.x * p.y);
}

float ValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(Hash21(i), Hash21(i + vec2(1, 0)), u.x),
               mix(Hash21(i + vec2(0, 1)), Hash21(i + vec2(1, 1)), u.x), u.y);
}

float Fbm(vec2 p) {
    float v = 0.0;
    float a = 0.5;
    for (int i = 0; i < 3; ++i) {
        v += ValueNoise(p) * a;
        p = p * 2.07 + vec2(13.1, 7.7);
        a *= 0.5;
    }
    return v;
}

float SampleShadowPCF(vec4 sc, vec3 N, vec3 L) {
    vec3 proj = sc.xyz / max(sc.w, 0.0001);
    vec2 uv = proj.xy * 0.5 + 0.5;
    if (uv.x < 0.01 || uv.x > 0.99 || uv.y < 0.01 || uv.y > 0.99 || proj.z < 0.0 || proj.z > 1.0) {
        return 1.0;
    }
    float bias = max(0.0028 * (1.0 - dot(N, L)), 0.0009);
    float texel = 1.0 / 2048.0;
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            float d = texture(shadowMap, uv + vec2(x, y) * texel * 1.4).r;
            lit += (proj.z - bias <= d) ? 1.0 : 0.0;
        }
    }
    float edge = max(abs(uv.x - 0.5), abs(uv.y - 0.5));
    return mix(lit / 9.0, 1.0, smoothstep(0.42, 0.49, edge));
}

vec3 AcesToneMap(vec3 x) {
    x *= 1.12;
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
    vec3 N = normalize(inNormal);
    vec3 V = normalize(ubo.cameraPos.xyz - inWorldPos);
    vec3 L = normalize(ubo.sunDir.xyz);
    vec3 H = normalize(V + L);

    float x = inWorldPos.x;
    float z = inWorldPos.z;
    float y = inWorldPos.y;
    float r = length(inWorldPos.xz);

    float nFine = ValueNoise(inWorldPos.xz * 0.45);
    float nMed = Fbm(inWorldPos.xz * 0.055);

    // Base biome terrain colors (already LINEAR space!)
    vec3 grassCol = mix(vec3(0.05, 0.16, 0.035), vec3(0.11, 0.27, 0.05), nMed) * (0.85 + 0.30 * nFine);
    vec3 desertCol = mix(vec3(0.38, 0.16, 0.065), vec3(0.55, 0.26, 0.11), nMed);
    // Sedimentary strata bands on canyon slopes!
    float strata = 0.85 + 0.22 * sin(y * 2.2 + nMed * 3.0);
    desertCol *= strata;
    vec3 rockCol = mix(vec3(0.12, 0.11, 0.105), vec3(0.22, 0.20, 0.19), nFine);
    vec3 sandCol = mix(vec3(0.48, 0.38, 0.20), vec3(0.58, 0.46, 0.25), nFine);
    vec3 snowCol = mix(vec3(0.68, 0.74, 0.82), vec3(0.86, 0.90, 0.96), nFine);

    // Slope rock exposure on steep cliffs
    float slopeRock = smoothstep(0.90, 0.70, N.y);
    float desertMask = smoothstep(26.0, 82.0, x) * smoothstep(155.0, 42.0, abs(z));
    vec3 albedo = mix(grassCol, desertCol, desertMask);
    albedo = mix(albedo, rockCol, max(slopeRock * 0.85, smoothstep(10.0, 16.5, y) * (1.0 - desertMask * 0.6)));
    // Golden coastal beach sand transitioning wet near waterline
    float sandMask = 1.0 - smoothstep(WATER_LEVEL + 0.4, WATER_LEVEL + 2.6, y);
    float wetSand = 1.0 - smoothstep(WATER_LEVEL - 0.1, WATER_LEVEL + 0.55, y);
    albedo = mix(albedo, sandCol * mix(1.0, 0.48, wetSand), sandMask);
    // Alpine snow cap above y=18.5
    float snowMask = smoothstep(17.5, 21.5, y) * smoothstep(0.55, 0.82, N.y);
    albedo = mix(albedo, snowCol, snowMask);

    float roughness = mix(0.88, 0.42, wetSand * sandMask);
    float metallic = 0.0;
    float emissive = 0.0;

    // Storm wet-road factor!
    float wetness = smoothstep(0.65, 1.05, ubo.skyHorizon.w);

    // PER-PIXEL RAZOR-SHARP ROAD & PLAZA RENDERING!
    float rd = abs(r - RING_RADIUS);
    float sd = (r < RING_RADIUS + 26.0) ? min(abs(x), abs(z)) : 999.0;
    bool onRing = (rd < ROAD_HALF_W + 0.85);
    bool onSpoke = (sd < SPOKE_HALF_W + 0.75 && r > PLAZA_RADIUS - 2.0 && r < RING_RADIUS + 24.0);

    if (onRing || onSpoke) {
        vec3 asphalt = mix(vec3(0.025, 0.028, 0.034), vec3(0.048, 0.052, 0.060), ValueNoise(inWorldPos.xz * 2.1));
        vec3 curb = vec3(0.42, 0.45, 0.49);
        vec3 paintYellow = vec3(0.85, 0.52, 0.04);
        vec3 paintWhite = vec3(0.75, 0.78, 0.82);

        float edgeDist = onRing ? rd : sd;
        float halfW = onRing ? ROAD_HALF_W : SPOKE_HALF_W;
        // Asphalt roadbed + white shoulder stripes + concrete curbs
        vec3 roadCol = asphalt;
        float shoulder = smoothstep(halfW - 0.55, halfW - 0.42, edgeDist) * (1.0 - smoothstep(halfW - 0.25, halfW - 0.14, edgeDist));
        roadCol = mix(roadCol, paintWhite, shoulder * 0.9);

        // Dashed golden centerlines (don't draw over intersections)
        bool atIntersect = (onRing && onSpoke);
        if (!atIntersect) {
            float along = onRing ? (atan(z, x) * RING_RADIUS) : ((abs(x) < abs(z)) ? abs(z) : abs(x));
            float dash = smoothstep(0.45, 0.52, fract(along / 9.0));
            float centerLine = (1.0 - smoothstep(0.14, 0.22, edgeDist)) * dash;
            roadCol = mix(roadCol, paintYellow, centerLine);
        }

        // Raised concrete curb band on outer edge
        float curbMask = smoothstep(halfW - 0.05, halfW + 0.12, edgeDist);
        roadCol = mix(roadCol, curb, curbMask);
        float blendOut = 1.0 - smoothstep(halfW + 0.55, halfW + 0.85, edgeDist);
        albedo = mix(albedo, roadCol, blendOut);
        roughness = mix(roughness, mix(0.62, 0.14, wetness), blendOut * (1.0 - curbMask));
        metallic = mix(metallic, wetness * 0.25, blendOut * (1.0 - curbMask));
    }

    // PER-PIXEL RAZOR-SHARP CENTRAL CITADEL PLAZA
    if (r < PLAZA_RADIUS + 1.5) {
        float plazaMask = 1.0 - smoothstep(PLAZA_RADIUS - 0.5, PLAZA_RADIUS + 1.2, r);
        vec2 grid = abs(fract(inWorldPos.xz * 0.25) - 0.5);
        float seam = smoothstep(0.02, 0.06, min(grid.x, grid.y));
        vec3 tileCol = mix(vec3(0.055, 0.062, 0.075), vec3(0.11, 0.125, 0.148), seam) * (0.94 + 0.10 * nFine);
        // Glowing architectural cyan telemetry rings
        float ring1 = 1.0 - smoothstep(0.16, 0.36, abs(r - 14.5));
        float ring2 = 1.0 - smoothstep(0.18, 0.42, abs(r - 28.5));
        float rings = max(ring1, ring2);
        tileCol = mix(tileCol, vec3(0.05, 0.65, 0.95), rings);
        albedo = mix(albedo, tileCol, plazaMask);
        roughness = mix(roughness, mix(0.45, 0.16, wetness), plazaMask);
        emissive = max(emissive, rings * plazaMask * 1.15);
    }

    int flags = int(ubo.sunColor.w + 0.5);
    bool enableShadows = (flags & 16) != 0;
    float NdotL = max(dot(N, L), 0.0);
    float shadow = enableShadows ? SampleShadowPCF(inShadowCoord, N, L) : 1.0;

    // Direct sun lighting + crisp specular sheen (wet roads shine!)
    vec3 direct = (albedo / 3.14159265) * ubo.sunColor.rgb * NdotL * shadow;
    float specPow = mix(10.0, 96.0, 1.0 - roughness);
    float specStr = mix(0.03, 0.48, 1.0 - roughness);
    direct += vec3(pow(max(dot(N, H), 0.0), specPow) * specStr) * ubo.sunColor.rgb * NdotL * shadow;

    float hemi = N.y * 0.5 + 0.5;
    vec3 skyBounce = mix(vec3(0.05, 0.06, 0.07), ubo.skyZenith.rgb * 0.38 + ubo.skyHorizon.rgb * 0.16, hemi);
    vec3 ambient = skyBounce * albedo;

    vec3 color = ambient + direct + albedo * emissive;

    // Crisp distant horizon haze
    float dist = length(ubo.cameraPos.xyz - inWorldPos);
    float fogFactor = 1.0 - exp(-pow(max(0.0, dist - 42.0) * ubo.sunDir.w, 1.45));
    color = mix(color, ubo.skyHorizon.rgb * 0.86, clamp(fogFactor, 0.0, 0.78));

    if ((flags & 4) != 0) color = AcesToneMap(color);
    else color = clamp(color, 0.0, 1.0);
    if ((flags & 8) == 0) color = pow(color, vec3(1.0 / 2.2));

    outColor = vec4(color, 1.0);
}
