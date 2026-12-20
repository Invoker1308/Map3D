layout(location = 0) in vec2 aCorner;   // goc cua o ky tu: (-1|1, -1|1)
// per-instance (1 ky tu): xem struct LabelGlyph
layout(location = 1) in vec4 aI0;       // xA, zA, hA, yOff
layout(location = 2) in vec4 aI1;       // tAx, tAz, xB, zB
layout(location = 3) in vec4 aI2;       // hB, tBx, tBz, hw
layout(location = 4) in vec4 aI3;       // hh, dirX, dirZ, -
layout(location = 5) in vec4 aUVRect;   // u0, v0, u1, v1

uniform mat4 uVP;
uniform float uExag;
uniform vec3 uCamPos;
uniform vec2 uCamRight;   // huong "ben phai man hinh" cua camera tren mat phang x/z

out vec2 vUV;
out float vDist;

void main()
{
    // chon cach dat chu sao cho huong doc cung chieu voi ben phai man hinh -> khong bao gio bi nguoc
    bool flip = dot(aI3.yz, uCamRight) < 0.0;
    vec2 c = flip ? aI1.zw : aI0.xy;
    vec2 t = flip ? aI2.yz : aI1.xy;
    float h = flip ? aI2.x : aI0.z;
    vec2 up = vec2(t.y, -t.x);
    vec2 xz = c + t * (aCorner.x * aI2.w) + up * (aCorner.y * aI3.x);

    vec3 p = vec3(xz.x, h * uExag + aI0.w, xz.y);
    float d = length(p - uCamPos);
    p.y += d * 0.0013;   // nam tren mat duong (duong duoc nang 0.0012*d)
    vUV = vec2(aCorner.x < 0.0 ? aUVRect.x : aUVRect.z, aCorner.y > 0.0 ? aUVRect.y : aUVRect.w);
    vDist = d;
    gl_Position = uVP * vec4(p, 1.0);
}
