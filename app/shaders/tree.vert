layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
layout(location = 3) in vec4 aInst;   // per-instance: x, z, h địa hình, tỉ lệ
layout(location = 4) in float aTint;  // per-instance: biến thiên màu

uniform mat4 uVP;
uniform float uExag;

out vec3 vWorld;
out vec3 vNormal;
out vec3 vColor;

void main()
{
    vec3 p = aPos * aInst.w + vec3(aInst.x, aInst.z * uExag, aInst.y);
    vWorld = p;
    vNormal = aNormal;
    vColor = aColor * (0.82 + 0.32 * aTint);
    gl_Position = uVP * vec4(p, 1.0);
}
