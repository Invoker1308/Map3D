in vec2 vUV;
in float vDist;

uniform sampler2D uAtlas;      // RGBA premultiplied
uniform float uFadeStart;
uniform float uFadeEnd;

out vec4 fragColor;

void main()
{
    vec4 c = texture(uAtlas, vUV);
    c *= 1.0 - smoothstep(uFadeStart, uFadeEnd, vDist);   // mo dan khi o xa
    if (c.a < 0.02) discard;
    fragColor = c;
}
