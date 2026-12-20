in vec3 vWorld;
in vec2 vRoad;
flat in int vStyle;

uniform vec3 uStyleColor[16];
uniform vec4 uStyleFlags[16];   // x: vạch giữa đứt, y: vạch mép, z: đường sắt

out vec4 fragColor;

void main()
{
    int s = vStyle % 16;
    bool noCenter = vStyle >= 16;
    vec3 c = uStyleColor[s];
    vec4 f = uStyleFlags[s];
    float a = abs(vRoad.y);
    float fw = fwidth(vRoad.x);
    float detail = 1.0 - smoothstep(0.6, 2.5, fw);    // tắt vạch kẻ khi ở xa
    const vec3 paint = vec3(0.93, 0.93, 0.90);
    if (f.x > 0.5 && !noCenter && vRoad.x > -50.0) {
        float dash = step(fract(vRoad.x / 9.0), 0.55);
        float line = 1.0 - smoothstep(0.035, 0.06, a);
        c = mix(c, paint, line * dash * detail * 0.9);
    }
    if (f.y > 0.5) {
        float e = smoothstep(0.84, 0.87, a) * (1.0 - smoothstep(0.92, 0.95, a));
        c = mix(c, paint, e * detail * 0.9);
    }
    if (f.z > 0.5) {
        float tie = step(fract(vRoad.x / 0.75), 0.4) * (1.0 - step(0.75, a));
        c = mix(c, vec3(0.40, 0.34, 0.28), tie * detail);
        float rail = 1.0 - smoothstep(0.03, 0.07, abs(a - 0.42));
        c = mix(c, vec3(0.74, 0.74, 0.77), rail * max(detail, 0.3));
    }
    fragColor = vec4(shade(c, vec3(0.0, 1.0, 0.0), vWorld, 1.0), 1.0);
}
