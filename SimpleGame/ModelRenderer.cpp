#include "stdafx.h"
#include "ModelRenderer.h"
#include "ShaderLoader.h"
#include "Dependencies/stb_image.h"
#include <cstddef>
#include <stdexcept>
#include <limits>
#include <cstring>
#include <algorithm>
#include <cmath>

namespace
{
    struct ModelDrawState
    {
        ~ModelDrawState()
        {
            // Explicit contract with Canvas: no per-actor glGet* driver round trips.
            // Both renderers bind their own program, VAO, buffers and textures before drawing.
            glBindVertexArray(0);
            glActiveTexture(GL_TEXTURE0);
            glDepthMask(GL_TRUE);
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
        }
    };

    bool SameShading(const ModelMaterial& a, const ModelMaterial& b)
    {
        return a.emissive.x == b.emissive.x && a.emissive.y == b.emissive.y &&
               a.emissive.z == b.emissive.z && a.alphaCutoff == b.alphaCutoff &&
               a.blend == b.blend && a.unlit == b.unlit;
    }
} // namespace

ModelRenderer::ModelRenderer()
{
    static_assert(sizeof(ModelMatrix) == 16 * sizeof(float));
    program = LoadShaderProgram("Shaders/Model.vs", "Shaders/Model.fs");
    GLint blockSize = 0;
    glGetIntegerv(GL_MAX_UNIFORM_BLOCK_SIZE, &blockSize);
    if (blockSize < (GLint)(ModelJointLimit * sizeof(ModelMatrix)))
    {
        glDeleteProgram(program);
        throw std::runtime_error("GPU uniform block is too small for model skins");
    }
    rootUniform = glGetUniformLocation(program, "u_Root");
    nodeUniform = glGetUniformLocation(program, "u_Node");
    skinUniform = glGetUniformLocation(program, "u_Skinned");
    footUniform = glGetUniformLocation(program, "u_Foot");
    zoomUniform = glGetUniformLocation(program, "u_Zoom");
    colorUniform = glGetUniformLocation(program, "u_Color");
    emissiveUniform = glGetUniformLocation(program, "u_Emissive");
    cutoffUniform = glGetUniformLocation(program, "u_AlphaCutoff");
    unlitUniform = glGetUniformLocation(program, "u_Unlit");
    viewSizeUniform = glGetUniformLocation(program, "u_CanvasSize");
    viewOriginUniform = glGetUniformLocation(program, "u_CanvasOrigin");
    hazeUniform = glGetUniformLocation(program, "u_Haze");
    instancedUniform = glGetUniformLocation(program, "u_Instanced");
    depthBaseUniform = glGetUniformLocation(program, "u_DepthBase");
    glUniformBlockBinding(program, glGetUniformBlockIndex(program, "SkinBlock"), 2);
    baseUvUniform = glGetUniformLocation(program, "u_BaseUv");
    emissiveUvUniform = glGetUniformLocation(program, "u_EmissiveUv");
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "u_BaseTexture"), 0);
    glUniform1i(glGetUniformLocation(program, "u_EmissiveTexture"), 1);
    glGenBuffers(1, &instanceBuffer);
    glGenBuffers(1, &bones);
    if (!bones)
    {
        glDeleteProgram(program);
        throw std::runtime_error("Cannot allocate skin uniform buffer");
    }
    glBindBuffer(GL_UNIFORM_BUFFER, bones);
    glBufferData(GL_UNIFORM_BUFFER, ModelJointLimit * sizeof(ModelMatrix), nullptr,
                 GL_DYNAMIC_DRAW);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
}

ModelRenderer::~ModelRenderer()
{
    ClearCache();
    glDeleteBuffers(1, &instanceBuffer);
    glDeleteBuffers(1, &bones);
    glDeleteProgram(program);
}

void ModelRenderer::ClearCache()
{
    staticQueue.clear();
    for (auto& entry : cache)
    {
        const auto& textures = entry.second.textures;
        glDeleteTextures((GLsizei)textures.size(), textures.data());
        for (auto& primitives : entry.second.meshes)
        {
            for (auto& mesh : primitives)
            {
                glDeleteVertexArrays(1, &mesh.vao);
                glDeleteBuffers(1, &mesh.vertices);
                glDeleteBuffers(1, &mesh.indices);
            }
        }
    }
    cache.clear();
    assemblies.clear();
}

void ModelRenderer::SetView(const CanvasView& value)
{
    view = value;
}

void ModelRenderer::SetHaze(const Haze& value)
{
    haze = value;
}

std::shared_ptr<const ModelAsset> ModelRenderer::MergeAssembly(const ModelActor& actor)
{
    if (actor.parts.size() < 2)
    {
        return {};
    }
    std::vector<uintptr_t> key;
    key.reserve(actor.parts.size());
    for (const auto& part : actor.parts)
    {
        if (!part.asset->textures.empty())
        {
            return {};
        }
        key.push_back(reinterpret_cast<uintptr_t>(part.asset.get()));
    }
    key.push_back(0);
    // Include exact palette values, not just the preset's mesh list or a collision-prone hash.
    for (const auto& entry : actor.materialOverrides)
    {
        key.push_back(entry.first.size());
        for (unsigned char character : entry.first)
        {
            key.push_back(character);
        }
        for (float component : {entry.second.x, entry.second.y, entry.second.z, entry.second.w})
        {
            uint32_t bits = 0;
            static_assert(sizeof(bits) == sizeof(component));
            std::memcpy(&bits, &component, sizeof(bits));
            key.push_back(bits);
        }
    }
    auto found = assemblies.find(key);
    if (found != assemblies.end())
    {
        return found->second.merged;
    }
    Assembly entry;
    for (const auto& part : actor.parts)
    {
        entry.owners.push_back(part.asset);
    }
    auto merged = std::make_shared<ModelAsset>();
    merged->meshes.emplace_back();
    int sharedSkin = -1;
    bool compatible = true;
    for (const auto& part : actor.parts)
    {
        if (part.pose != actor.parts.front().pose)
        {
            compatible = false;
            break;
        }
        for (const auto& node : part.asset->nodes)
        {
            if (node.mesh < 0 || !node.inScene)
            {
                continue;
            }
            if (node.skin < 0 || part.sharedSkins.at(node.skin) < 0)
            {
                compatible = false;
                break;
            }
            const int palette = part.sharedSkins[node.skin];
            if (sharedSkin < 0)
            {
                sharedSkin = palette;
            }
            if (palette != sharedSkin)
            {
                compatible = false;
                break;
            }
            for (const auto& primitive : part.asset->meshes[node.mesh].primitives)
            {
                const auto& material = part.asset->materials[primitive.material];
                // Transparent primitives retain their authored order through the original path.
                if (material.blend || material.baseColor.w < .999f ||
                    std::any_of(
                        primitive.vertices.begin(), primitive.vertices.end(),
                        [](const auto& vertex)
                        {
                            return vertex.color.w < .999f;
                        }))
                {
                    compatible = false;
                    break;
                }
                size_t bucket = 0;
                for (; bucket < merged->materials.size(); ++bucket)
                {
                    if (SameShading(material, merged->materials[bucket]))
                    {
                        break;
                    }
                }
                if (bucket == merged->materials.size())
                {
                    auto bakedMaterial = material;
                    bakedMaterial.baseColor = {1, 1, 1, 1};
                    bakedMaterial.name = "NPC_Batch_" + std::to_string(bucket);
                    merged->materials.push_back(bakedMaterial);
                    merged->meshes.front().primitives.emplace_back();
                    merged->meshes.front().primitives.back().material = bucket;
                }
                auto& target = merged->meshes.front().primitives[bucket];
                if (target.vertices.size() + primitive.vertices.size() >
                    (std::numeric_limits<uint32_t>::max)())
                {
                    throw std::runtime_error("Merged NPC mesh exceeds index range");
                }
                const auto offset = uint32_t(target.vertices.size());
                target.vertices.insert(target.vertices.end(), primitive.vertices.begin(),
                                       primitive.vertices.end());
                const auto override = actor.materialOverrides.find(material.name);
                const auto color = override == actor.materialOverrides.end() ? material.baseColor
                                                                             : override->second;
                // Flat material colors become vertex colors, so compatible materials share a draw.
                // The immutable source assets and each actor's animated pose remain separate.
                for (size_t i = offset; i < target.vertices.size(); ++i)
                {
                    auto& value = target.vertices[i].color;
                    value = {value.x * color.x, value.y * color.y, value.z * color.z,
                             value.w * color.w};
                }
                for (uint32_t index : primitive.indices)
                {
                    target.indices.push_back(index + offset);
                }
            }
            if (!compatible)
            {
                break;
            }
        }
        if (!compatible)
        {
            break;
        }
    }
    if (compatible && sharedSkin >= 0 && !merged->materials.empty())
    {
        ModelNode node;
        node.mesh = 0;
        node.skin = sharedSkin;
        node.inScene = true;
        merged->nodes.push_back(node);
        entry.merged = merged;
    }
    auto result = entry.merged;
    assemblies.emplace(std::move(key), std::move(entry));
    return result;
}

size_t ModelRenderer::CachedAssetCount() const
{
    return cache.size();
}

const ModelRenderer::GpuAsset& ModelRenderer::Upload(
    const std::shared_ptr<const ModelAsset>& source)
{
    const auto& asset = *source;
    auto found = cache.find(&asset);
    if (found != cache.end())
    {
        return found->second;
    }
    auto& gpu = cache[&asset];
    gpu.owner = source;
    try
    {
        gpu.textures.resize(asset.textures.size());
        glActiveTexture(GL_TEXTURE0);
        glGenTextures((GLsizei)gpu.textures.size(), gpu.textures.data());
        stbi_set_flip_vertically_on_load(true);
        for (size_t i = 0; i < asset.textures.size(); ++i)
        {
            const auto& texture = asset.textures[i];
            const auto* bytes = texture.encoded.data();
            const int length = (int)texture.encoded.size();
            int width = 0, height = 0, channels = 0;
            if (!gpu.textures[i] ||
                !stbi_info_from_memory(bytes, length, &width, &height, &channels) || width > 8192 ||
                height > 8192)
            {
                throw std::runtime_error("Invalid model texture");
            }
            std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
                stbi_load_from_memory(bytes, length, &width, &height, &channels, STBI_rgb_alpha),
                stbi_image_free);
            if (!pixels)
            {
                throw std::runtime_error("Cannot decode model texture");
            }
            glBindTexture(GL_TEXTURE_2D, gpu.textures[i]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_SRGB8_ALPHA8, width, height, 0, GL_RGBA,
                         GL_UNSIGNED_BYTE, pixels.get());
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, texture.wrapS);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, texture.wrapT);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glGenerateMipmap(GL_TEXTURE_2D);
        }
        gpu.meshes.resize(asset.meshes.size());
        for (size_t i = 0; i < asset.meshes.size(); ++i)
        {
            for (const auto& primitive : asset.meshes[i].primitives)
            {
                gpu.meshes[i].emplace_back();
                auto& mesh = gpu.meshes[i].back();
                glGenVertexArrays(1, &mesh.vao);
                glGenBuffers(1, &mesh.vertices);
                glGenBuffers(1, &mesh.indices);
                if (!mesh.vao || !mesh.vertices || !mesh.indices)
                {
                    throw std::runtime_error("Model GPU allocation failed");
                }
                glBindVertexArray(mesh.vao);
                glBindBuffer(GL_ARRAY_BUFFER, mesh.vertices);
                glBufferData(GL_ARRAY_BUFFER, primitive.vertices.size() * sizeof(ModelVertex),
                             primitive.vertices.data(), GL_STATIC_DRAW);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.indices);
                glBufferData(GL_ELEMENT_ARRAY_BUFFER, primitive.indices.size() * sizeof(uint32_t),
                             primitive.indices.data(), GL_STATIC_DRAW);
                const size_t offsets[] = {offsetof(ModelVertex, position),
                                          offsetof(ModelVertex, normal),
                                          offsetof(ModelVertex, color),
                                          offsetof(ModelVertex, joints),
                                          offsetof(ModelVertex, weights),
                                          offsetof(ModelVertex, joints) + 4 * sizeof(uint32_t),
                                          offsetof(ModelVertex, weights) + 4 * sizeof(float),
                                          offsetof(ModelVertex, uv0),
                                          offsetof(ModelVertex, uv1)};
                const GLint sizes[] = {3, 3, 4, 4, 4, 4, 4, 2, 2};
                for (GLuint attribute = 0; attribute < std::size(sizes); ++attribute)
                {
                    glEnableVertexAttribArray(attribute);
                    if (attribute == 3 || attribute == 5)
                    {
                        glVertexAttribIPointer(attribute, sizes[attribute], GL_UNSIGNED_INT,
                                               sizeof(ModelVertex),
                                               reinterpret_cast<const void*>(offsets[attribute]));
                    }
                    else
                    {
                        glVertexAttribPointer(attribute, sizes[attribute], GL_FLOAT, GL_FALSE,
                                              sizeof(ModelVertex),
                                              reinterpret_cast<const void*>(offsets[attribute]));
                    }
                }
                mesh.count = (GLsizei)primitive.indices.size();
            }
        }
    }
    catch (...)
    {
        ClearCache();
        throw;
    }
    glBindVertexArray(0);
    return gpu;
}

void ModelRenderer::Draw(const ModelActor& actor, Vec2 foot, float zoom, Canvas& canvas,
                         float opacity, bool batchParts)
{
    canvas.Flush(RenderStats::FlushReason::Other);
    const ModelDrawState previousState;
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    if (globalDepth)
    {
        // World pass: depth is shared with every other model and was cleared once.
        glDepthFunc(GL_LEQUAL);
    }
    else
    {
        // Preserve the 2.5D scene graph's painter order; depth is local to this actor.
        glClear(GL_DEPTH_BUFFER_BIT);
    }
    glUseProgram(program);
    glUniform1i(instancedUniform, 0);
    glUniform1f(depthBaseUniform, globalDepth ? actor.Position().x + actor.Position().y : 0.f);
    glBindBufferBase(GL_UNIFORM_BUFFER, 2, bones);
    const ModelMatrix root =
        ModelTRS({}, {0, std::sin(actor.yaw * .5f), 0, std::cos(actor.yaw * .5f)},
                 {actor.scale, actor.scale, actor.scale});
    glUniformMatrix4fv(rootUniform, 1, GL_FALSE, root.values.data());
    glUniform2f(footUniform, foot.x, foot.y);
    glUniform1f(zoomUniform, zoom);
    glUniform2f(viewSizeUniform, view.width, view.height);
    glUniform2f(viewOriginUniform, view.origin.x, view.origin.y);
    glUniform4f(hazeUniform, haze.color.r, haze.color.g, haze.color.b, haze.strength);
    const bool opaque = actor.opacity * opacity >= .999f &&
                        std::none_of(actor.materialOverrides.begin(), actor.materialOverrides.end(),
                                     [](const auto& entry)
                                     {
                                         return entry.second.w < .999f;
                                     });
    const auto merged = batchParts && opaque ? MergeAssembly(actor) : nullptr;
    const void* lastPalette = nullptr;
    for (int pass = 0; pass < 2; ++pass)
    {
        glDepthMask(pass == 0 ? GL_TRUE : GL_FALSE);
        const size_t partCount = merged ? 1 : actor.parts.size();
        for (size_t partIndex = 0; partIndex < partCount; ++partIndex)
        {
            const auto& part = actor.parts[partIndex];
            const auto& source = merged ? merged : part.asset;
            const auto& asset = *source;
            const auto& gpu = Upload(source);
            for (size_t nodeIndex = 0; nodeIndex < asset.nodes.size(); ++nodeIndex)
            {
                const auto& node = asset.nodes[nodeIndex];
                if (node.mesh < 0 || !node.inScene)
                {
                    continue;
                }
                const auto& primitives = asset.meshes[node.mesh].primitives;
                if (std::none_of(primitives.begin(), primitives.end(),
                                 [&](const auto& primitive)
                                 {
                                     return asset.materials[primitive.material].blend ==
                                            (pass == 1);
                                 }))
                {
                    continue;
                }
                const ModelMatrix identity;
                const ModelMatrix& transform =
                    node.skin >= 0 ? identity : part.pose->WorldMatrices()[nodeIndex];
                glUniformMatrix4fv(nodeUniform, 1, GL_FALSE, transform.values.data());
                glUniform1i(skinUniform, node.skin >= 0 ? 1 : 0);
                if (node.skin >= 0)
                {
                    const auto& palette =
                        merged ? part.pose->SkinMatrices(node.skin) : part.SkinMatrices(node.skin);
                    if (lastPalette != palette.data())
                    {
                        glBindBuffer(GL_UNIFORM_BUFFER, bones);
                        // A previous actor may still be using this buffer on the GPU.
                        glBufferData(GL_UNIFORM_BUFFER, ModelJointLimit * sizeof(ModelMatrix),
                                     nullptr, GL_STREAM_DRAW);
                        glBufferSubData(GL_UNIFORM_BUFFER, 0, palette.size() * sizeof(ModelMatrix),
                                        palette.data());
                        lastPalette = palette.data();
                    }
                }
                for (size_t p = 0; p < asset.meshes[node.mesh].primitives.size(); ++p)
                {
                    const auto& primitive = asset.meshes[node.mesh].primitives[p];
                    const auto& material = asset.materials[primitive.material];
                    if (material.blend != (pass == 1))
                    {
                        continue;
                    }
                    auto override = merged ? actor.materialOverrides.end()
                                           : actor.materialOverrides.find(material.name);
                    auto color = override == actor.materialOverrides.end() ? material.baseColor
                                                                           : override->second;
                    glUniform4f(colorUniform, color.x, color.y, color.z,
                                color.w * actor.opacity * opacity);
                    glUniform3f(emissiveUniform, material.emissive.x, material.emissive.y,
                                material.emissive.z);
                    glUniform1f(cutoffUniform, material.alphaCutoff);
                    glUniform1i(unlitUniform, material.unlit ? 1 : 0);
                    glUniform1i(baseUvUniform, material.baseTexture >= 0 ? material.baseUv : -1);
                    glUniform1i(emissiveUvUniform,
                                material.emissiveTexture >= 0 ? material.emissiveUv : -1);
                    if (material.baseTexture >= 0)
                    {
                        glActiveTexture(GL_TEXTURE0);
                        glBindTexture(GL_TEXTURE_2D, gpu.textures[material.baseTexture]);
                    }
                    if (material.emissiveTexture >= 0)
                    {
                        glActiveTexture(GL_TEXTURE1);
                        glBindTexture(GL_TEXTURE_2D, gpu.textures[material.emissiveTexture]);
                    }
                    const auto& mesh = gpu.meshes[node.mesh][p];
                    glBindVertexArray(mesh.vao);
                    glDrawElements(GL_TRIANGLES, mesh.count, GL_UNSIGNED_INT, nullptr);
                    // A fixed category: building "Model/<material>" strings per draw call
                    // cost an allocation and a map lookup for every model part every frame.
                    static const std::string category = "Model/Actor";
                    RenderStats::DrawCall(category, 1, RenderStats::FlushReason::Other);
                }
            }
        }
    }
}

void ModelRenderer::BeginWorld()
{
    globalDepth = true;
    staticQueue.clear();
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
}

void ModelRenderer::EndWorld()
{
    globalDepth = false;
    staticQueue.clear();
}

bool ModelRenderer::QueueStatic(const ModelActor& actor, Vec2 foot, float zoom)
{
    (void)zoom;
    if (!globalDepth || actor.parts.size() != 1 || actor.opacity < .999f ||
        !actor.materialOverrides.empty())
    {
        return false;
    }
    const auto& part = actor.parts.front();
    const auto& asset = part.asset;
    if (!asset || !part.pose || !asset->clips.empty() ||
        std::any_of(asset->nodes.begin(), asset->nodes.end(),
                    [](const ModelNode& node)
                    {
                        return node.skin >= 0;
                    }))
    {
        return false;
    }
    auto& group = staticQueue[asset.get()];
    if (!group.asset)
    {
        group.asset = asset;
        group.pose = part.pose;
    }
    const Vec2 ground = actor.Position();
    group.instances.push_back({foot.x, foot.y, ground.x + ground.y, actor.scale,
                               std::cos(actor.yaw), std::sin(actor.yaw)});
    return true;
}

void ModelRenderer::SetMaterial(const ModelMaterial& material, ModelVec4 color, const GpuAsset& gpu)
{
    glUniform4f(colorUniform, color.x, color.y, color.z, color.w);
    glUniform3f(emissiveUniform, material.emissive.x, material.emissive.y, material.emissive.z);
    glUniform1f(cutoffUniform, material.alphaCutoff);
    glUniform1i(unlitUniform, material.unlit ? 1 : 0);
    glUniform1i(baseUvUniform, material.baseTexture >= 0 ? material.baseUv : -1);
    glUniform1i(emissiveUvUniform, material.emissiveTexture >= 0 ? material.emissiveUv : -1);
    if (material.baseTexture >= 0)
    {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, gpu.textures[material.baseTexture]);
    }
    if (material.emissiveTexture >= 0)
    {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, gpu.textures[material.emissiveTexture]);
    }
}

void ModelRenderer::FlushStatic(Canvas& canvas, float zoom)
{
    if (staticQueue.empty())
    {
        return;
    }
    canvas.Flush(RenderStats::FlushReason::Other);
    const ModelDrawState previousState;
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDepthFunc(GL_LEQUAL);
    glUseProgram(program);
    glUniform1i(instancedUniform, 1);
    glUniform1i(skinUniform, 0);
    glUniform1f(zoomUniform, zoom);
    glUniform2f(viewSizeUniform, view.width, view.height);
    glUniform2f(viewOriginUniform, view.origin.x, view.origin.y);
    glUniform4f(hazeUniform, haze.color.r, haze.color.g, haze.color.b, haze.strength);
    static const std::string category = "Model/StaticInstanced";
    // Opaque materials of every group first, then blended ones without depth writes.
    for (int pass = 0; pass < 2; ++pass)
    {
        glDepthMask(pass == 0 ? GL_TRUE : GL_FALSE);
        for (const auto& entry : staticQueue)
        {
            const auto& group = entry.second;
            const auto& asset = *group.asset;
            const auto& gpu = Upload(group.asset);
            bool uploaded = false;
            for (size_t nodeIndex = 0; nodeIndex < asset.nodes.size(); ++nodeIndex)
            {
                const auto& node = asset.nodes[nodeIndex];
                if (node.mesh < 0 || !node.inScene)
                {
                    continue;
                }
                const auto& primitives = asset.meshes[node.mesh].primitives;
                for (size_t p = 0; p < primitives.size(); ++p)
                {
                    const auto& material = asset.materials[primitives[p].material];
                    if (material.blend != (pass == 1))
                    {
                        continue;
                    }
                    if (!uploaded)
                    {
                        // Orphan, then fill: a previous group may still be reading the buffer.
                        glBindBuffer(GL_ARRAY_BUFFER, instanceBuffer);
                        const auto bytes = group.instances.size() * sizeof(InstanceData);
                        glBufferData(GL_ARRAY_BUFFER, bytes, nullptr, GL_STREAM_DRAW);
                        glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, group.instances.data());
                        uploaded = true;
                    }
                    glUniformMatrix4fv(nodeUniform, 1, GL_FALSE,
                                       group.pose->WorldMatrices()[nodeIndex].values.data());
                    SetMaterial(material, material.baseColor, gpu);
                    const auto& mesh = gpu.meshes[node.mesh][p];
                    glBindVertexArray(mesh.vao);
                    glBindBuffer(GL_ARRAY_BUFFER, instanceBuffer);
                    glEnableVertexAttribArray(9);
                    glVertexAttribPointer(9, 4, GL_FLOAT, GL_FALSE, sizeof(InstanceData), nullptr);
                    glVertexAttribDivisor(9, 1);
                    glEnableVertexAttribArray(10);
                    glVertexAttribPointer(10, 2, GL_FLOAT, GL_FALSE, sizeof(InstanceData),
                                          reinterpret_cast<const void*>(4 * sizeof(float)));
                    glVertexAttribDivisor(10, 1);
                    glDrawElementsInstanced(GL_TRIANGLES, mesh.count, GL_UNSIGNED_INT, nullptr,
                                            (GLsizei)group.instances.size());
                    // Leave the shared mesh VAO as Draw expects it: no per-instance arrays.
                    glDisableVertexAttribArray(9);
                    glDisableVertexAttribArray(10);
                    RenderStats::DrawCall(category, (int)group.instances.size(),
                                          RenderStats::FlushReason::Other);
                }
            }
        }
    }
    glUniform1i(instancedUniform, 0);
    staticQueue.clear();
}
