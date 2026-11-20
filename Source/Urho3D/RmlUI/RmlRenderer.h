// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#pragma once


#include "Urho3D/Container/Ptr.h"
#include "Urho3D/RenderPipeline/BatchStateCache.h"

#include <RmlUi/Core/RenderInterface.h>


namespace Urho3D
{

class Context;
class DrawCommandQueue;
class DynamicIndexBuffer;
class DynamicVertexBuffer;
class Texture2D;

namespace Detail
{

class URHO3D_API RmlRenderer : public Object, public Rml::RenderInterface
{
    URHO3D_OBJECT(RmlRenderer, Object);

public:
    explicit RmlRenderer(Context* context);

    void BeginRendering();
    void EndRendering();

    /// Rml::RenderInterface implementation
    /// @{
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i size) override;
    void ReleaseTexture(Rml::TextureHandle textureHandle) override;
    Rml::TextureHandle LoadTexture(Rml::Vector2i& sizeOut, const Rml::String& source) override;

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices) override;
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture) override;
    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;
    void EnableScissorRegion(bool enable) override;
    void SetScissorRegion(Rml::Rectanglei region) override;
    void SetTransform(const Rml::Matrix4f* transform) override;
    /// @}

private:
    /// Perform initialization tasks that require graphics subsystem.
    void InitializeGraphics();
    Material* GetBatchMaterial(Texture2D* texture);

    /// Default materials
    /// @{
    SharedPtr<Material> noTextureMaterial_;
    SharedPtr<Material> alphaMapMaterial_;
    SharedPtr<Material> diffMapMaterial_;
    /// @}

    /// Cached between frames and calls
    /// @{
    SharedPtr<DefaultUIBatchStateCache> batchStateCache_;
    SharedPtr<DynamicVertexBuffer> vertexBuffer_;
    SharedPtr<DynamicIndexBuffer> indexBuffer_;
    /// @}

    /// Constant between BeginRendering/EndRendering
    /// @{
    UIBatchStateCreateContext batchStateCreateContext_;
    bool flipRect_{};
    bool isRenderSurfaceSRGB_{};
    IntVector2 viewportSize_{};
    DrawCommandQueue* drawQueue_{};
    ea::vector<SharedPtr<Texture2D>> textures_{};
    Matrix4 projection_;
    /// @}

    bool scissorEnabled_ = false;
    IntRect scissor_;

    bool transformEnabled_ = false;
    Matrix3x4 transform_;
};

}   // namespace Detail

}   // namespace Urho3D
