in vec3 vWorld;
in vec3 vNormal;
in vec3 vColor;

out vec4 fragColor;

void main()
{
    fragColor = vec4(shade(vColor, normalize(vNormal), vWorld, 1.0), 1.0);
}
