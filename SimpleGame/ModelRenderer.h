#pragma once
#include "Canvas.h"
#include "ModelActor.h"
#include <cstdint>

class ModelRenderer
{
public:

    ModelRenderer();
    ~ModelRenderer();
    ModelRenderer(const ModelRenderer&) = delete;
    ModelRenderer& operator=(const ModelRenderer&) = delete;
    void Draw(const ModelActor& actor, Vec2 screenFoot, float zoom, Canvas& canvas,
              float opacity = 1, bool batchParts = true);
    void ClearCache();
    size_t CachedAssetCount() const;
    void SetView(const CanvasView& view);
    void SetHaze(const Haze& value);

    // World pass. Between BeginWorld and EndWorld all models share one depth buffer (cleared
    // once) keyed by their ground position, instead of clearing depth for every actor. That
    // lets identical static props be drawn with one instanced call each (QueueStatic +
    // FlushStatic). Outside a world pass Draw keeps the old per-actor depth (used by tests).
    void BeginWorld();
    void EndWorld();

    bool GlobalDepth() const
    {
        return globalDepth;
    }

    // Depth value of a ground point, for 2D shapes (shadows) that must hide behind models.
    static float GroundDepth(Vec2 grid)
    {
        const float z = -(grid.x + grid.y) * .002f;
        return z < -.99f ? -.99f : (z > .99f ? .99f : z);
    }

    // Returns false when the actor cannot be instanced (animated, skinned, several parts,
    // transparent or recolored); draw it with Draw instead.
    bool QueueStatic(const ModelActor& actor, Vec2 screenFoot, float zoom);
    void FlushStatic(Canvas& canvas, float zoom);

private:

    struct Mesh
    {
        GLuint vao = 0, vertices = 0, indices = 0;
        GLsizei count = 0;
    };

    struct GpuAsset
    {
        std::shared_ptr<const ModelAsset> owner;
        std::vector<GLuint> textures;
        std::vector<std::vector<Mesh>> meshes;
    };

    GLuint program = 0, bones = 0;
    GLint rootUniform = -1, nodeUniform = -1, skinUniform = -1, footUniform = -1;
    GLint zoomUniform = -1, colorUniform = -1, emissiveUniform = -1, cutoffUniform = -1;
    GLint unlitUniform = -1, baseUvUniform = -1, emissiveUvUniform = -1;
    GLint viewSizeUniform = -1, viewOriginUniform = -1, hazeUniform = -1;
    GLint instancedUniform = -1, depthBaseUniform = -1;
    GLuint instanceBuffer = 0;
    bool globalDepth = false;

    struct InstanceData
    {
        float footX, footY, depthBase, scale, cosYaw, sinYaw;
    };

    struct StaticGroup
    {
        std::shared_ptr<const ModelAsset> asset;
        std::shared_ptr<ModelInstance> pose; // static pose shared by every instance
        std::vector<InstanceData> instances;
    };

    std::map<const ModelAsset*, StaticGroup> staticQueue;
    void SetMaterial(const ModelMaterial& material, ModelVec4 color, const GpuAsset& gpu);
    CanvasView view;
    Haze haze;
    std::map<const ModelAsset*, GpuAsset> cache;

    struct Assembly
    {
        std::shared_ptr<const ModelAsset> merged;
        std::vector<std::shared_ptr<const ModelAsset>> owners;
    };

    std::map<std::vector<uintptr_t>, Assembly> assemblies;
    std::shared_ptr<const ModelAsset> MergeAssembly(const ModelActor& actor);
    const GpuAsset& Upload(const std::shared_ptr<const ModelAsset>& asset);
};
