in vec3 vWorld;
in vec3 vNormal;
in vec2 vUV;

uniform sampler2D uGround;

out vec4 fragColor;

void main()
{
    vec3 albedo = texture(uGround, vUV).rgb;
    fragColor = vec4(shade(albedo, normalize(vNormal), vWorld, 1.0), 1.0);
}
