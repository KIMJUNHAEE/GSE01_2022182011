#version 330 core
layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Normal;
layout(location = 2) in vec4 a_Color;
layout(location = 3) in uvec4 a_Joints0;
layout(location = 4) in vec4 a_Weights0;
layout(location = 5) in uvec4 a_Joints1;
layout(location = 6) in vec4 a_Weights1;
layout(location = 7) in vec2 a_Uv0;
layout(location = 8) in vec2 a_Uv1;
// Instanced static props: foot (screen), depth base, scale / cos and sin of yaw.
layout(location = 9) in vec4 i_Placement;
layout(location = 10) in vec2 i_Yaw;

layout(std140) uniform SkinBlock
{
    mat4 u_Bones[128];
};

uniform mat4 u_Root;
uniform mat4 u_Node;
uniform bool u_Skinned;
uniform vec2 u_Foot;
uniform bool u_Instanced;
// Ground position (grid x + y) of the actor: models share one depth buffer across the world.
uniform float u_DepthBase;
uniform float u_Zoom;
uniform vec2 u_CanvasSize;
uniform vec2 u_CanvasOrigin;
out vec3 normal;
out vec4 vertexColor;
out vec2 uv0;
out vec2 uv1;
out vec2 canvasPosition;

void main()
{
    mat4 deformation = u_Node;
    if (u_Skinned)
    {
        deformation = u_Bones[a_Joints0.x] * a_Weights0.x + u_Bones[a_Joints0.y] * a_Weights0.y +
                      u_Bones[a_Joints0.z] * a_Weights0.z + u_Bones[a_Joints0.w] * a_Weights0.w +
                      u_Bones[a_Joints1.x] * a_Weights1.x + u_Bones[a_Joints1.y] * a_Weights1.y +
                      u_Bones[a_Joints1.z] * a_Weights1.z + u_Bones[a_Joints1.w] * a_Weights1.w;
    }
    mat4 root = u_Root;
    vec2 foot = u_Foot;
    float depthBase = u_DepthBase;
    if (u_Instanced)
    {
        // Same rotation about +Y and uniform scale as ModelTRS on the CPU.
        float c = i_Yaw.x, s = i_Yaw.y, k = i_Placement.w;
        root = mat4(vec4(c * k, 0.0, -s * k, 0.0), vec4(0.0, k, 0.0, 0.0),
                    vec4(s * k, 0.0, c * k, 0.0), vec4(0.0, 0.0, 0.0, 1.0));
        foot = i_Placement.xy;
        depthBase = i_Placement.z;
    }
    mat4 transform = root * deformation;
    vec3 p = (transform * vec4(a_Position, 1.0)).xyz;
    vec2 pixel = foot + vec2((p.x - p.z) * 42.0, (p.x + p.z) * 21.0 - p.y * 42.0) * u_Zoom;
    canvasPosition = pixel;
    pixel -= u_CanvasOrigin;
    gl_Position = vec4(pixel.x * 2.0 / u_CanvasSize.x - 1.0, 1.0 - pixel.y * 2.0 / u_CanvasSize.y,
                       clamp(-(depthBase + p.x + p.z + p.y) * 0.002, -0.99, 0.99), 1.0);
    mat3 basis = mat3(transform);
    normal = abs(determinant(basis)) > 0.0000001 ? transpose(inverse(basis)) * a_Normal : a_Normal;
    vertexColor = a_Color;
    uv0 = vec2(a_Uv0.x, 1.0 - a_Uv0.y);
    uv1 = vec2(a_Uv1.x, 1.0 - a_Uv1.y);
}
