// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#include "Urho3D/Precompiled.h"

#include "Urho3D/RmlUI/RmlRenderer.h"

#include "Urho3D/Core/Context.h"
#include "Urho3D/Graphics/GraphicsEvents.h"
#include "Urho3D/Graphics/IndexBuffer.h"
#include "Urho3D/Graphics/Material.h"
#include "Urho3D/Graphics/Texture2D.h"
#include "Urho3D/Graphics/VertexBuffer.h"
#include "Urho3D/IO/Log.h"
#include "Urho3D/Math/Matrix4.h"
#include "Urho3D/Resource/Image.h"
#include "Urho3D/Resource/ResourceCache.h"
#include "Urho3D/RenderAPI/DrawCommandQueue.h"
#include "Urho3D/RenderAPI/RenderAPIUtils.h"
#include "Urho3D/RenderAPI/RenderContext.h"
#include "Urho3D/RenderAPI/RenderDevice.h"
#include "Urho3D/RenderAPI/RenderScope.h"
#include "Urho3D/RenderPipeline/ShaderConsts.h"

#include "Urho3D/DebugNew.h"

namespace Urho3D
{

namespace Detail
{

namespace
{

/// Internal vertex type used to render RmlUI geometry.
struct RmlVertex
{
    Vector3 position_;
    unsigned color_;
    Vector2 texCoord_;
};

/// Internal RmlUI texture holder.
struct CachedRmlTexture
{
    SharedPtr<Image> image_;
    SharedPtr<Texture2D> texture_;
    /// Generated textures have premultiplied alpha. Loaded textures do not.
    bool premultiplied_{};
};

/// RmlUI keeps the vertex and index data valid until ReleaseGeometry.
struct CompiledRmlGeometry
{
    Rml::Span<const Rml::Vertex> vertices_;
    Rml::Span<const int> indices_;
};

/// Wrap CachedRmlTexture pointer to RmlUI handle.
Rml::TextureHandle WrapTextureHandle(CachedRmlTexture* texture) { return reinterpret_cast<Rml::TextureHandle>(texture); }

/// Unwrap RmlUI handle to CachedRmlTexture pointer.
CachedRmlTexture* UnwrapTextureHandle(Rml::TextureHandle texture) { return reinterpret_cast<CachedRmlTexture*>(texture); }

/// Roughly transform scissor rect.
IntRect TransformScissorRect(const IntRect& rect, const Matrix3x4& transform)
{
    const Vector3 corners[4] = {
        {static_cast<float>(rect.left_), static_cast<float>(rect.top_), 0.0f},
        {static_cast<float>(rect.right_), static_cast<float>(rect.top_), 0.0f},
        {static_cast<float>(rect.right_), static_cast<float>(rect.bottom_), 0.0f},
        {static_cast<float>(rect.left_), static_cast<float>(rect.bottom_), 0.0f}
    };

    IntVector2 minCorner{M_MAX_INT, M_MAX_INT}, maxCorner{M_MIN_INT, M_MIN_INT};
    for (const Vector3& corner : corners)
    {
        const IntVector2 transformedCorner = VectorRoundToInt((transform * corner).ToVector2());
        minCorner = VectorMin(minCorner, transformedCorner);
        maxCorner = VectorMax(maxCorner, transformedCorner);
    }
    return {minCorner, maxCorner};
}

}

RmlRenderer::RmlRenderer(Context* context)
    : Object(context)
{
    InitializeGraphics();
    SubscribeToEvent(E_SCREENMODE, &RmlRenderer::InitializeGraphics);
}

void RmlRenderer::BeginRendering()
{
    auto renderDevice = GetSubsystem<RenderDevice>();
    RenderContext* renderContext = renderDevice->GetRenderContext();

    drawQueue_ = renderDevice->GetDefaultQueue();
    vertexBuffer_->Discard();
    indexBuffer_->Discard();
    drawQueue_->Reset();
    textures_.clear();

    VertexBuffer* vertexBuffer = vertexBuffer_->GetVertexBuffer();
    IndexBuffer* indexBuffer = indexBuffer_->GetIndexBuffer();

    drawQueue_->SetVertexBuffers({vertexBuffer});
    drawQueue_->SetIndexBuffer(indexBuffer);

    batchStateCreateContext_.vertexBuffer_ = vertexBuffer;
    batchStateCreateContext_.indexBuffer_ = indexBuffer;

    const RenderBackend backend = renderDevice->GetBackend();
    const PipelineStateOutputDesc& outputDesc = renderContext->GetCurrentRenderTargetsDesc();
    const bool isSwapChain = renderContext->IsSwapChainRenderTarget();
    isRenderSurfaceSRGB_ = IsTextureFormatSRGB(outputDesc.renderTargetFormats_[0]);
    viewportSize_ = renderContext->GetCurrentViewport().Size();

    // On OpenGL, flip the projection if rendering to a texture so that the texture can be addressed in the
    // same way as a render texture produced on Direct3D.
    flipRect_ = !isSwapChain && backend == RenderBackend::OpenGL;

    const Vector2 invScreenSize = Vector2::ONE / viewportSize_.ToVector2();
    Vector2 scale(2.0f * invScreenSize.x_, -2.0f * invScreenSize.y_);
    Vector2 offset(-1.0f, 1.0f);
    if (flipRect_)
    {
        offset.y_ = -offset.y_;
        scale.y_ = -scale.y_;
    }

    const float farClip_ = 1000.0f;
    projection_ = Matrix4::IDENTITY;
    projection_.m00_ = scale.x_;
    projection_.m03_ = offset.x_;
    projection_.m11_ = scale.y_;
    projection_.m13_ = offset.y_;
    projection_.m22_ = 1.0f / farClip_;
    projection_.m23_ = 0.0f;
    projection_.m33_ = 1.0f;
}

void RmlRenderer::EndRendering()
{
    auto renderDevice = GetSubsystem<RenderDevice>();
    RenderContext* renderContext = renderDevice->GetRenderContext();
    const RenderScope renderScope(renderContext, "RmlRenderer::EndRendering");

    vertexBuffer_->Commit();
    indexBuffer_->Commit();
    renderContext->Execute(drawQueue_);
    drawQueue_ = nullptr;
}

void RmlRenderer::InitializeGraphics()
{
    auto renderDevice = GetSubsystem<RenderDevice>();
    if (!renderDevice)
        return;

    batchStateCache_ = MakeShared<DefaultUIBatchStateCache>(context_);

    vertexBuffer_ = MakeShared<DynamicVertexBuffer>(context_);
    vertexBuffer_->Initialize(1024, VertexBuffer::GetElements(MASK_POSITION | MASK_COLOR | MASK_TEXCOORD1));
    indexBuffer_ = MakeShared<DynamicIndexBuffer>(context_);
    indexBuffer_->Initialize(1024, true);

    const ea::string baseDefines = "VERTEXCOLOR ";
    const ea::string alphaMapDefines = baseDefines + "ALPHAMAP ";
    const ea::string diffMapDefines = baseDefines + "DIFFMAP ";

    noTextureMaterial_ = Material::CreateBaseMaterial(context_, "v2/X_Basic", baseDefines, baseDefines);
    alphaMapMaterial_ = Material::CreateBaseMaterial(context_, "v2/X_Basic", alphaMapDefines, alphaMapDefines);
    diffMapMaterial_ = Material::CreateBaseMaterial(context_, "v2/X_Basic", diffMapDefines, diffMapDefines);
}

Material* RmlRenderer::GetBatchMaterial(Texture2D* texture)
{
    if (!texture)
        return noTextureMaterial_;
    else if (texture->GetFormat() == TextureFormat::TEX_FORMAT_R8_UNORM)
        return alphaMapMaterial_;
    else
        return diffMapMaterial_;
}

Rml::CompiledGeometryHandle RmlRenderer::CompileGeometry(
    Rml::Span<const Rml::Vertex> vertices, Rml::Span<const int> indices)
{
    return reinterpret_cast<Rml::CompiledGeometryHandle>(new CompiledRmlGeometry{vertices, indices});
}

void RmlRenderer::ReleaseGeometry(Rml::CompiledGeometryHandle geometry)
{
    delete reinterpret_cast<CompiledRmlGeometry*>(geometry);
}

void RmlRenderer::RenderGeometry(
    Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle textureHandle)
{
    auto renderDevice = GetSubsystem<RenderDevice>();
    RenderContext* renderContext = renderDevice->GetRenderContext();

    const auto* compiledGeometry = reinterpret_cast<const CompiledRmlGeometry*>(geometry);
    const Rml::Vertex* vertices = compiledGeometry->vertices_.data();
    const int* indices = compiledGeometry->indices_.data();
    const unsigned num_vertices = compiledGeometry->vertices_.size();
    const unsigned num_indices = compiledGeometry->indices_.size();

    CachedRmlTexture* cachedTexture = UnwrapTextureHandle(textureHandle);
    // Vertex colors are premultiplied. Loaded textures are not, so draw them with straight alpha.
    const bool straightAlpha = cachedTexture && !cachedTexture->premultiplied_;

    const auto [firstVertex, vertexData] = vertexBuffer_->AddVertices(num_vertices);
    const auto [firstIndex, indexData] = indexBuffer_->AddIndices(num_indices);

    RmlVertex* destVertices = reinterpret_cast<RmlVertex*>(vertexData);
    for (unsigned i = 0; i < num_vertices; ++i)
    {
        destVertices[i].position_.x_ = vertices[i].position.x + translation.x;
        destVertices[i].position_.y_ = vertices[i].position.y + translation.y;
        destVertices[i].position_.z_ = 0.0f;
        const Rml::Colourb color = straightAlpha ? vertices[i].colour.ToNonPremultiplied()
                                                 : Rml::Colourb{vertices[i].colour.red, vertices[i].colour.green,
                                                       vertices[i].colour.blue, vertices[i].colour.alpha};
        destVertices[i].color_ = (color.alpha << 24u) | (color.blue << 16u) | (color.green << 8u) | color.red;
        destVertices[i].texCoord_.x_ = vertices[i].tex_coord.x;
        destVertices[i].texCoord_.y_ = vertices[i].tex_coord.y;
    }

    unsigned* destIndices = reinterpret_cast<unsigned*>(indexData);
    for (unsigned i = 0; i < num_indices; ++i)
        destIndices[i] = indices[i] + firstVertex;

    // Restore texture data if lost
    Texture2D* texture = cachedTexture ? cachedTexture->texture_ : nullptr;
    if (texture && texture->IsDataLost())
    {
        texture->SetData(cachedTexture->image_);
        texture->ClearDataLost();
    }

    Material* material = GetBatchMaterial(texture);
    Pass* pass = material->GetDefaultPass();

    const unsigned samplerStateHash = texture ? texture->GetSamplerStateDesc().ToHash() : 0;
    batchStateCreateContext_.defaultSampler_ = texture ? &texture->GetSamplerStateDesc() : nullptr;

    const UIBatchStateKey batchStateKey{isRenderSurfaceSRGB_, renderContext->GetCurrentRenderTargetsDesc(), material,
        pass, straightAlpha ? BLEND_ALPHA : BLEND_PREMULALPHA, samplerStateHash};
    PipelineState* pipelineState = batchStateCache_->GetOrCreatePipelineState(batchStateKey, batchStateCreateContext_);

    IntRect scissor;
    if (!scissorEnabled_)
        scissor = IntRect{IntVector2::ZERO, viewportSize_};
    else if (transformEnabled_)
        scissor = TransformScissorRect(scissor_, transform_);
    else
        scissor = scissor_;

    drawQueue_->SetScissorRect(scissor);
    drawQueue_->SetPipelineState(pipelineState);

    if (texture)
    {
        drawQueue_->AddShaderResource(ShaderResources::Albedo, texture);
        textures_.emplace_back(texture);
    }
    drawQueue_->CommitShaderResources();

    if (drawQueue_->BeginShaderParameterGroup(SP_CAMERA, false))
    {
        drawQueue_->AddShaderParameter(VSP_VIEWPROJ, projection_);
        drawQueue_->CommitShaderParameterGroup(SP_CAMERA);
    }

    if (drawQueue_->BeginShaderParameterGroup(SP_MATERIAL, false))
    {
        drawQueue_->AddShaderParameter(PSP_MATDIFFCOLOR, Color::WHITE.ToVector4());
        drawQueue_->CommitShaderParameterGroup(SP_MATERIAL);
    }

    if (drawQueue_->BeginShaderParameterGroup(SP_OBJECT, true))
    {
        drawQueue_->AddShaderParameter(VSP_MODEL, transform_);
        drawQueue_->CommitShaderParameterGroup(SP_OBJECT);
    }

    drawQueue_->DrawIndexed(firstIndex, num_indices);
}

void RmlRenderer::EnableScissorRegion(bool enable)
{
    scissorEnabled_ = enable;
}

void RmlRenderer::SetScissorRegion(Rml::Rectanglei region)
{
    scissor_.left_ = region.Left();
    scissor_.top_ = region.Top();
    scissor_.bottom_ = region.Bottom();
    scissor_.right_ = region.Right();

    if (flipRect_)
    {
        int top = scissor_.top_;
        int bottom = scissor_.bottom_;
        scissor_.top_ = viewportSize_.y_ - bottom;
        scissor_.bottom_ = viewportSize_.y_ - top;
    }

    // TODO: Support transformed scissors by doing scissor test on CPU
}

Rml::TextureHandle RmlRenderer::LoadTexture(Rml::Vector2i& sizeOut, const Rml::String& source)
{
    ResourceCache* cache = context_->GetSubsystem<ResourceCache>();
    Texture2D* texture = cache->GetResource<Texture2D>(source.c_str());
    if (texture)
    {
        sizeOut.x = texture->GetWidth();
        sizeOut.y = texture->GetHeight();
        texture->AddRef();
    }
    auto cachedTexture = new CachedRmlTexture{ nullptr, SharedPtr(texture) };
    return WrapTextureHandle(cachedTexture);
}

Rml::TextureHandle RmlRenderer::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i size)
{
    auto image = MakeShared<Image>(context_);
    image->SetSize(size.x, size.y, 4);
    image->SetData(source.data());

    auto texture = MakeShared<Texture2D>(context_);
    texture->SetData(image);

    auto cachedTexture = new CachedRmlTexture{ image, texture, true };
    return WrapTextureHandle(cachedTexture);
}

void RmlRenderer::ReleaseTexture(Rml::TextureHandle textureHandle)
{
    CachedRmlTexture* cachedTexture = UnwrapTextureHandle(textureHandle);
    delete cachedTexture;
}

void RmlRenderer::SetTransform(const Rml::Matrix4f* transform)
{
    transformEnabled_ = transform != nullptr;
    transform_ = transform ? Matrix3x4(Matrix4(transform->data())) : Matrix3x4::IDENTITY;
}

}   // namespace Detail

}   // namespace Urho3D
