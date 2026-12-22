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
    vec4 materialParams; // x=metallic, y=roughness, z=emissive, w=detailGrid(0 or 1)
} obj;

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec4 inColor;

layout(location = 0) out vec4 outColor;

const float PI = 3.14159265359;

float DistributionGGX(vec3 N, vec3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float denom = (NdotH * NdotH * (a2 - 1.0) + 1.0);
    return a2 / max(PI * denom * denom, 0.0001);
}

float GeometrySchlickGGX(float NdotV, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdotV / max(NdotV * (1.0 - k) + k, 0.0001);
}

float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness) {
    return GeometrySchlickGGX(max(dot(N, V), 0.0), roughness) *
           GeometrySchlickGGX(max(dot(N, L), 0.0), roughness);
}

vec3 FresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 AcesToneMap(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

void main() {
    vec3 N = normalize(inNormal);
    vec3 V = normalize(ubo.cameraPos.xyz - inWorldPos);
    vec3 L = normalize(ubo.sunDir.xyz);
    vec3 H = normalize(V + L);

    vec3 albedo = inColor.rgb;
    float metallic = clamp(obj.materialParams.x, 0.0, 1.0);
    float roughness = clamp(obj.materialParams.y, 0.05, 1.0);
    float emissive = max(obj.materialParams.z, 0.0);

    // Subtle procedural window/panel detail on architectural surfaces (w == 1.0)
    if (obj.materialParams.w > 0.5) {
        vec2 grid = abs(fract(inUv * vec2(4.0, 8.0) - 0.5) - 0.5);
        float frame = smoothstep(0.06, 0.11, min(grid.x, grid.y));
        float isSide = 1.0 - smoothstep(0.7, 0.9, abs(N.y));
        albedo = mix(albedo * 0.65, albedo, mix(1.0, frame, isSide * 0.65));
        roughness = mix(0.14, roughness, mix(1.0, frame, isSide * 0.65));
        metallic = mix(0.75, metallic, mix(1.0, frame, isSide * 0.5));
    }

    int flags = int(ubo.sunColor.w + 0.5);
    bool enableGGX = (flags & 1) != 0;
    bool enableAces = (flags & 4) != 0;
    bool swapchainIsSrgb = (flags & 8) != 0;

    float NdotL = max(dot(N, L), 0.0);
    vec3 radiance = ubo.sunColor.rgb;
    vec3 directLighting = vec3(0.0);

    if (enableGGX) {
        vec3 F0 = mix(vec3(0.04), albedo, metallic);
        float NDF = DistributionGGX(N, H, roughness);
        float G = GeometrySmith(N, V, L, roughness);
        vec3 F = FresnelSchlick(max(dot(H, V), 0.0), F0);

        vec3 numerator = NDF * G * F;
        float denom = max(4.0 * max(dot(N, V), 0.0) * NdotL, 0.001);
        vec3 specular = numerator / denom;

        vec3 kS = F;
        vec3 kD = (vec3(1.0) - kS) * (1.0 - metallic);
        directLighting = (kD * albedo / PI + specular) * radiance * NdotL;
    } else {
        // Entry-level mobile GPU fast path (LOW preset)
        float spec = pow(max(dot(N, H), 0.0), mix(8.0, 48.0, 1.0 - roughness));
        directLighting = (albedo * 0.9 + vec3(spec * 0.25)) * radiance * NdotL * 0.4;
    }

    // Hemisphere sky-to-ground ambient approximation + subtle ground contact AO
    float hemi = N.y * 0.5 + 0.5;
    vec3 skyBounce = mix(vec3(0.11, 0.12, 0.11), ubo.skyZenith.rgb * 0.68, hemi);
    float contactAo = clamp(inWorldPos.y * 0.45 + 0.68, 0.55, 1.0);
    vec3 ambient = skyBounce * albedo * mix(1.0, 0.35, metallic) * contactAo;

    // Fresnel sky reflection sheen for metallic objects
    float fresnelRim = pow(1.0 - max(dot(N, V), 0.0), 4.0);
    vec3 refl = mix(ubo.skyHorizon.rgb, ubo.skyZenith.rgb, clamp(reflect(-V, N).y * 0.5 + 0.5, 0.0, 1.0));
    ambient += refl * metallic * (1.0 - roughness * 0.7) * 0.42 + ubo.skyHorizon.rgb * fresnelRim * 0.10;

    vec3 color = ambient + directLighting + albedo * emissive;

    // Exponential distance fog matching the sky horizon
    float dist = length(ubo.cameraPos.xyz - inWorldPos);
    float fogFactor = 1.0 - exp(-pow(dist * ubo.sunDir.w, 1.45));
    color = mix(color, ubo.skyHorizon.rgb * 0.92, clamp(fogFactor, 0.0, 0.96));

    if (enableAces) {
        color = AcesToneMap(color);
    } else {
        color = clamp(color, 0.0, 1.0);
    }

    if (!swapchainIsSrgb) {
        color = pow(color, vec3(1.0 / 2.2));
    }

    outColor = vec4(color, 1.0);
}
