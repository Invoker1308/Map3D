layout(location = 0) in vec4 aA;   // x, z, h địa hình, yOff
layout(location = 1) in vec3 aB;   // dọc đường (m), ngang đường (-1..1), style

uniform mat4 uVP;
uniform float uExag;
uniform vec3 uCamPos;

out vec3 vWorld;
out vec2 vRoad;
flat out int vStyle;

void main()
{
    vec3 p = vec3(aA.x, aA.z * uExag + aA.w, aA.y);
    // nâng nhẹ theo khoảng cách: bù sai số giữa lưới địa hình LOD thô và mặt đường
    p.y += length(p - uCamPos) * 0.0012;
    vWorld = p;
    vRoad = aB.xy;
    vStyle = int(aB.z + 0.5);
    gl_Position = uVP * vec4(p, 1.0);
}
