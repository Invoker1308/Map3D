in vec3 vWorld;
in vec3 vNormal;
in vec3 vColor;
in vec2 vWall;
flat in int vKind;

uniform int uWindows;

out vec4 fragColor;

void main()
{
    vec3 n = normalize(vNormal);
    vec3 albedo = vColor;
    float ao = 1.0;
    if (vKind > 0) {
        // tối dần sát chân tường (giả ambient occlusion)
        ao = mix(0.6, 1.0, smoothstep(0.0, 5.0, vWall.y));
        if (vKind == 1 && uWindows == 1) {
            // cửa sổ sinh bằng shader: không tốn thêm tam giác nào
            const float floorH = 3.2, bay = 3.1;
            vec2 g = vec2(fract(vWall.x / bay), fract(vWall.y / floorH));
            float fw = max(fwidth(vWall.x / bay), fwidth(vWall.y / floorH));
            float fade = 1.0 - smoothstep(0.18, 0.45, fw);   // ở xa: mờ dần, tránh nhiễu moiré
            float wx = smoothstep(0.18, 0.22, g.x) * (1.0 - smoothstep(0.78, 0.82, g.x));
            float wy = smoothstep(0.30, 0.34, g.y) * (1.0 - smoothstep(0.80, 0.84, g.y));
            float w = wx * wy * step(0.0, vWall.y) * fade;
            vec3 glass = mix(vec3(0.24, 0.29, 0.36), uSkyAmbient * 0.75, 0.25 + 0.35 * (1.0 - abs(n.y)));
            albedo = mix(albedo, glass, w * 0.85);
            // gờ sàn mỗi tầng
            float ledge = (1.0 - smoothstep(0.0, 0.04, g.y)) * fade * step(0.5, vWall.y);
            albedo *= 1.0 - 0.12 * ledge;
        }
    }
    fragColor = vec4(shade(albedo, n, vWorld, ao), 1.0);
}
