layout(location = 0) in vec3 aPos;     // y: độ cao tương đối so với chân nhà
layout(location = 1) in float aBase;   // độ cao địa hình tại chân nhà
layout(location = 2) in vec4 aNormal;  // GL_BYTE chuẩn hóa
layout(location = 3) in vec4 aColor;   // rgb + kind (GL_UNSIGNED_BYTE, không chuẩn hóa alpha → dùng *255)
layout(location = 4) in vec2 aWall;    // dọc tường (m), độ cao (m)

uniform mat4 uVP;
uniform float uExag;

out vec3 vWorld;
out vec3 vNormal;
out vec3 vColor;
out vec2 vWall;
flat out int vKind;

void main()
{
    vec3 p = vec3(aPos.x, aBase * uExag + aPos.y, aPos.z);
    vWorld = p;
    vNormal = aNormal.xyz;
    vColor = aColor.rgb;
    vKind = int(aColor.a * 255.0 + 0.5);
    vWall = aWall;
    gl_Position = uVP * vec4(p, 1.0);
}
