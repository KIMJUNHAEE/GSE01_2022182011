#version 330 core
in vec3 normal;
in vec4 vertexColor;
in vec2 uv0;
in vec2 uv1;
uniform sampler2D u_BaseTexture;
uniform sampler2D u_EmissiveTexture;
uniform int u_BaseUv;
uniform int u_EmissiveUv;
uniform vec4 u_Color;
uniform vec3 u_Emissive;
uniform float u_AlphaCutoff;
uniform bool u_Unlit;
out vec4 fragColor;

void main()
{
    vec4 base = u_Color * vertexColor;
    if (u_BaseUv >= 0)
    {
        base *= texture(u_BaseTexture, u_BaseUv == 0 ? uv0 : uv1);
    }
    if (base.a < u_AlphaCutoff || base.a <= 0.001)
    {
        discard;
    }
    float light =
        u_Unlit ? 1.0
                : 0.38 + 0.62 * max(dot(normalize(normal), normalize(vec3(-0.5, 1.0, 0.6))), 0.0);
    vec3 emission = u_Emissive;
    if (u_EmissiveUv >= 0)
    {
        emission *= texture(u_EmissiveTexture, u_EmissiveUv == 0 ? uv0 : uv1).rgb;
    }
    vec3 linearColor = base.rgb * light + emission;
    fragColor = vec4(pow(max(linearColor, vec3(0.0)), vec3(1.0 / 2.2)), base.a);
}
