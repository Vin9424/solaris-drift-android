#version 450

layout(set = 0, binding = 0) uniform GlobalUBO {
    mat4 view;
    mat4 proj;
    mat4 viewProj;
    mat4 lightViewProj;
    vec4 cameraPos;      // xyz = eye pos, w = timeSec
    vec4 sunDir;         // xyz = dir TO sun, w = fogDensity
    vec4 sunColor;       // rgb = sun radiance, w = flags (bit0=GGX, bit1=clouds, bit2=ACES, bit3=swapchainIsSRGB, bit4=shadows)
    vec4 camForward;
    vec4 camRight;
    vec4 camUp;          // w = preRotationRad
    vec4 skyZenith;
    vec4 skyHorizon;     // w = waveChoppiness
} ubo;

layout(set = 0, binding = 1) uniform sampler2D shadowMap;

layout(push_constant) uniform ObjectPush {
    mat4 model;
    vec4 baseColor;
    vec4 materialParams; // x=metallic, y=roughness, z=emissive, w=facadeGrid(1=tower)
} obj;

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec4 inColor;
layout(location = 4) in vec4 inShadowCoord;

layout(location = 0) out vec4 outColor;

const float PI = 3.14159265359;

float DistributionGGX(vec3 N, vec3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float d = (NdotH * NdotH * (a2 - 1.0) + 1.0);
    return a2 / max(PI * d * d, 0.0001);
}

float GeometrySchlickGGX(float NdotV, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdotV / max(NdotV * (1.0 - k) + k, 0.0001);
}

vec3 FresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 AcesToneMap(vec3 x) {
    x *= 1.12; // Punchy crisp daylight exposure
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

float SampleShadowPCF(vec4 sc, vec3 N, vec3 L) {
    vec3 proj = sc.xyz / max(sc.w, 0.0001);
    vec2 uv = proj.xy * 0.5 + 0.5;
    if (uv.x < 0.01 || uv.x > 0.99 || uv.y < 0.01 || uv.y > 0.99 || proj.z < 0.0 || proj.z > 1.0) {
        return 1.0;
    }
    float bias = max(0.0028 * (1.0 - dot(N, L)), 0.0008);
    float texel = 1.0 / 2048.0;
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            float d = texture(shadowMap, uv + vec2(x, y) * texel * 1.4).r;
            lit += (proj.z - bias <= d) ? 1.0 : 0.0;
        }
    }
    // Fade smoothly near shadow frustum edges
    float edge = max(abs(uv.x - 0.5), abs(uv.y - 0.5));
    float fade = smoothstep(0.42, 0.49, edge);
    return mix(lit / 9.0, 1.0, fade);
}

void main() {
    vec3 N = normalize(inNormal);
    vec3 V = normalize(ubo.cameraPos.xyz - inWorldPos);
    vec3 L = normalize(ubo.sunDir.xyz);
    vec3 H = normalize(V + L);

    // Properly decode authored sRGB vertex/push colors into linear space!
    vec3 albedo = pow(max(inColor.rgb, vec3(0.0)), vec3(2.2));
    float metallic = clamp(obj.materialParams.x, 0.0, 1.0);
    float roughness = clamp(obj.materialParams.y, 0.06, 1.0);
    float emissive = max(obj.materialParams.z, 0.0);

    // Sleek futuristic glass curtain-wall skyscraper facades (w == 1.0)
    if (obj.materialParams.w > 0.5) {
        float isSide = 1.0 - smoothstep(0.7, 0.9, abs(N.y));
        if (isSide > 0.1) {
            vec2 winUv = vec2(inWorldPos.x + inWorldPos.z, inWorldPos.y) * vec2(0.32, 0.28);
            vec2 cell = fract(winUv);
            vec2 id = floor(winUv);
            float mullion = smoothstep(0.05, 0.10, cell.x) * smoothstep(0.05, 0.10, 1.0 - cell.x) *
                            smoothstep(0.10, 0.16, cell.y) * smoothstep(0.06, 0.12, 1.0 - cell.y);
            float litWin = step(0.84, fract(sin(dot(id, vec2(12.9898, 78.233))) * 43758.5453));
            vec3 glassTint = mix(vec3(0.03, 0.07, 0.13), vec3(0.08, 0.18, 0.28), smoothstep(0.0, 22.0, inWorldPos.y));
            vec3 frameCol = albedo * 0.55;
            albedo = mix(albedo, mix(frameCol, glassTint, mullion), isSide);
            metallic = mix(metallic, mix(0.35, 0.88, mullion), isSide);
            roughness = mix(roughness, mix(0.45, 0.10, mullion), isSide);
            emissive += litWin * mullion * isSide * 0.38;
        }
    }

    int flags = int(ubo.sunColor.w + 0.5);
    bool enableGGX = (flags & 1) != 0;
    bool enableAces = (flags & 4) != 0;
    bool swapchainIsSrgb = (flags & 8) != 0;
    bool enableShadows = (flags & 16) != 0;

    float NdotL = max(dot(N, L), 0.0);
    float shadow = (enableShadows && emissive < 0.5) ? SampleShadowPCF(inShadowCoord, N, L) : 1.0;

    vec3 directLighting = vec3(0.0);
    if (enableGGX) {
        vec3 F0 = mix(vec3(0.04), albedo, metallic);
        float NDF = DistributionGGX(N, H, roughness);
        float G = GeometrySchlickGGX(max(dot(N, V), 0.0), roughness) * GeometrySchlickGGX(NdotL, roughness);
        vec3 F = FresnelSchlick(max(dot(H, V), 0.0), F0);
        vec3 specular = (NDF * G * F) / max(4.0 * max(dot(N, V), 0.0) * NdotL, 0.001);
        vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
        directLighting = (kD * albedo / PI + specular) * ubo.sunColor.rgb * NdotL * shadow;
    } else {
        float spec = pow(max(dot(N, H), 0.0), mix(8.0, 48.0, 1.0 - roughness));
        directLighting = (albedo + vec3(spec * 0.25)) * ubo.sunColor.rgb * NdotL * shadow * 0.4;
    }

    // Crisp hemisphere sky/ground GI (darker rich shadows vs bright sunlit tops!)
    float hemi = N.y * 0.5 + 0.5;
    vec3 skyBounce = mix(vec3(0.05, 0.06, 0.07), ubo.skyZenith.rgb * 0.42 + ubo.skyHorizon.rgb * 0.14, hemi);
    vec3 ambient = skyBounce * albedo * mix(1.0, 0.28, metallic);

    // Environment sky reflection on metallic car paint, glass & chrome
    vec3 reflDir = reflect(-V, N);
    vec3 skyRefl = mix(ubo.skyHorizon.rgb * 0.75, ubo.skyZenith.rgb * 1.15, clamp(reflDir.y * 0.65 + 0.25, 0.0, 1.0));
    ambient += skyRefl * metallic * (1.0 - roughness * 0.75) * 0.62;

    // Subtle rim light to keep silhouette crisp against sky/hills
    float rim = pow(1.0 - max(dot(N, V), 0.0), 4.5);
    ambient += ubo.skyHorizon.rgb * rim * 0.06 * (1.0 - roughness * 0.5);

    vec3 emissiveCol = pow(max(inColor.rgb, vec3(0.0)), vec3(1.8)) * emissive * 1.85;
    vec3 color = ambient + directLighting + emissiveCol;

    // Gentle clear atmospheric aerial perspective (NOT milky fog soup!)
    float dist = length(ubo.cameraPos.xyz - inWorldPos);
    float fogFactor = 1.0 - exp(-pow(max(0.0, dist - 28.0) * ubo.sunDir.w, 1.55));
    color = mix(color, ubo.skyHorizon.rgb * 0.85, clamp(fogFactor, 0.0, 0.78));

    if (enableAces) color = AcesToneMap(color);
    else color = clamp(color, 0.0, 1.0);
    if (!swapchainIsSrgb) color = pow(color, vec3(1.0 / 2.2));

    outColor = vec4(color, 1.0);
}
