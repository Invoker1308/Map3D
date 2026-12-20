layout(location = 0) in vec3 aPos;    // x, z, h
layout(location = 1) in vec2 aGrad;   // dh/dx, dh/dz
layout(location = 2) in vec2 aUV;

uniform mat4 uVP;
uniform float uExag;

out vec3 vWorld;
out vec3 vNormal;
out vec2 vUV;

void main()
{
    vec3 p = vec3(aPos.x, aPos.z * uExag, aPos.y);
    vWorld = p;
    vNormal = normalize(vec3(-aGrad.x * uExag, 1.0, -aGrad.y * uExag));
    vUV = aUV;
    gl_Position = uVP * vec4(p, 1.0);
}
