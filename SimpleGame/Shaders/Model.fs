#version 330 core
in vec3 normal;
in vec4 vertexColor;
in vec2 uv0;
in vec2 uv1;
in vec2 canvasPosition;
uniform sampler2D u_BaseTexture;
uniform sampler2D u_EmissiveTexture;
uniform int u_BaseUv;
uniform int u_EmissiveUv;
uniform vec4 u_Color;
uniform vec3 u_Emissive;
uniform float u_AlphaCutoff;
uniform bool u_Unlit;
uniform vec2 u_CanvasSize;
uniform vec2 u_CanvasOrigin;
uniform vec4 u_Haze; // same atmospheric haze as Canvas.fs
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
    // Lighting in linear space:
    //   hemisphere ambient - cool night sky from above, warm ground bounce from below
    //   sun                - one soft key light from the upper left (as before)
    //   rim                - a teal edge facing away from the isometric camera, so characters
    //                        separate from the floor and the blue backdrop
    vec3 light = vec3(1.0);
    vec3 rim = vec3(0.0);
    if (!u_Unlit)
    {
        vec3 n = normalize(normal);
        vec3 sunDirection = normalize(vec3(-0.5, 1.0, 0.6));
        vec3 toCamera = normalize(vec3(1.0, 1.0, 1.0));
        vec3 sky = vec3(0.46, 0.53, 0.72);
        vec3 ground = vec3(0.30, 0.26, 0.23);
        vec3 ambient = mix(ground, sky, n.y * 0.5 + 0.5) * 0.85;
        vec3 sun = vec3(1.0, 0.95, 0.86) * 0.62 * max(dot(n, sunDirection), 0.0);
        light = ambient + sun;
        float edge = 1.0 - max(dot(n, toCamera), 0.0);
        rim = vec3(0.36, 0.78, 0.86) * pow(edge, 3.0) * 0.22;
    }
    vec3 emission = u_Emissive;
    if (u_EmissiveUv >= 0)
    {
        emission *= texture(u_EmissiveTexture, u_EmissiveUv == 0 ? uv0 : uv1).rgb;
    }
    vec3 linearColor = base.rgb * light + rim * base.a + emission;
    vec3 display = pow(max(linearColor, vec3(0.0)), vec3(1.0 / 2.2));
    if (u_Haze.a > 0.0)
    {
        vec2 center = u_CanvasOrigin + u_CanvasSize * 0.5;
        float distance = length(canvasPosition - center) / (length(u_CanvasSize) * 0.5);
        display = mix(display, u_Haze.rgb, smoothstep(0.5, 1.0, distance) * u_Haze.a);
    }
    fragColor = vec4(display, base.a);
}
