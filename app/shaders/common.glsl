// ---- chiếu sáng dùng chung cho mọi vật thể ----
uniform vec3 uSunDir;          // hướng tới mặt trời (đã chuẩn hóa)
uniform vec3 uSunColor;
uniform vec3 uSkyAmbient;
uniform vec3 uGroundAmbient;
uniform vec3 uCamPos;
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform sampler2DShadow uShadowMap;
uniform mat4 uLightVP;
uniform int uShadows;
uniform float uShadowOffset;   // độ lệch theo pháp tuyến (m) chống "shadow acne"

float shadowFactor(vec3 wp, vec3 n)
{
    if (uShadows == 0) return 1.0;
    vec4 lp = uLightVP * vec4(wp + n * uShadowOffset, 1.0);
    vec3 p = lp.xyz / lp.w * 0.5 + 0.5;
    if (p.x <= 0.0 || p.x >= 1.0 || p.y <= 0.0 || p.y >= 1.0 || p.z >= 1.0) return 1.0;
    vec2 ts = 1.0 / vec2(textureSize(uShadowMap, 0));
    float s = 0.0;
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            s += texture(uShadowMap, vec3(p.xy + vec2(x, y) * ts, p.z - 0.00015));
    return s / 9.0;
}

vec3 applyFog(vec3 c, vec3 wp)
{
    float d = length(wp - uCamPos) * uFogDensity;
    return mix(c, uFogColor, clamp(1.0 - exp(-d * d), 0.0, 1.0));
}

vec3 shade(vec3 albedo, vec3 n, vec3 wp, float ao)
{
    float sh = shadowFactor(wp, n);
    float diff = max(dot(n, uSunDir), 0.0);
    vec3 amb = mix(uGroundAmbient, uSkyAmbient, n.y * 0.5 + 0.5);
    vec3 c = albedo * (amb * ao + uSunColor * diff * sh);
    return applyFog(c, wp);
}
