in vec2 vNdc;

uniform mat4 uInvVP;
uniform vec3 uCamPos;
uniform vec3 uHorizon;
uniform vec3 uZenith;
uniform vec3 uSunDir;

out vec4 fragColor;

void main()
{
    vec4 w = uInvVP * vec4(vNdc, 1.0, 1.0);
    vec3 dir = normalize(w.xyz / w.w - uCamPos);
    float t = clamp(dir.y, 0.0, 1.0);
    vec3 c = mix(uHorizon, uZenith, pow(t, 0.55));
    float s = max(dot(dir, uSunDir), 0.0);
    c += vec3(1.0, 0.92, 0.75) * pow(s, 600.0) * 0.9 + vec3(1.0, 0.85, 0.6) * pow(s, 10.0) * 0.12;
    fragColor = vec4(c, 1.0);
}
