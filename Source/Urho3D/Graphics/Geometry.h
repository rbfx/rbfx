// Copyright (c) 2008-2022 the Urho3D project.
// Copyright (c) 2022-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#pragma once

#include <EASTL/shared_array.h>

#include "Urho3D/Container/IndexAllocator.h"
#include "Urho3D/Core/Object.h"
#include "Urho3D/Graphics/GraphicsDefs.h"
#include "Urho3D/Graphics/PipelineStateTracker.h"

namespace Urho3D
{

class IndexBuffer;
class Matrix3x4;
class Ray;
class VertexBuffer;

/// Defines one or more vertex buffers, an index buffer and a draw range.
class URHO3D_API Geometry : public Object, public PipelineStateTracker, public IDFamily<Geometry>
{
    URHO3D_OBJECT(Geometry, Object);

public:
    /// Construct with one empty vertex buffer.
    explicit Geometry(Context* context);
    /// Destruct.
    ~Geometry() override;

    /// Register object with the engine.
    static void RegisterObject(Context* context);

    /// Set number of vertex buffers.
    /// @property
    bool SetNumVertexBuffers(unsigned num);
    /// Set a vertex buffer by index.
    bool SetVertexBuffer(unsigned index, VertexBuffer* buffer);
    /// Set all vertex buffers at once.
    void SetVertexBuffers(const ea::vector<SharedPtr<VertexBuffer>>& vertexBuffers);
    /// Set the index buffer.
    /// @property
    void SetIndexBuffer(IndexBuffer* buffer);
    /// Set the draw range.
    bool SetDrawRange(PrimitiveType type, unsigned indexStart, unsigned indexCount, bool getUsedVertexRange = true);
    /// Set the draw range.
    bool SetDrawRange(PrimitiveType type, unsigned indexStart, unsigned indexCount, unsigned vertexStart, unsigned vertexCount,
        bool checkIllegal = true);
    /// Set the LOD distance.
    /// @property
    void SetLodDistance(float distance);
    /// Override raw vertex data to be returned for CPU-side operations.
    void SetRawVertexData(const ea::shared_array<unsigned char>& data, const ea::vector<VertexElement>& elements);
    /// Override raw vertex data to be returned for CPU-side operations using a legacy vertex bitmask.
    void SetRawVertexData(const ea::shared_array<unsigned char>& data, unsigned elementMask);
    /// Override raw index data to be returned for CPU-side operations.
    void SetRawIndexData(const ea::shared_array<unsigned char>& data, unsigned indexSize);

    /// Return all vertex buffers.
    const ea::vector<SharedPtr<VertexBuffer> >& GetVertexBuffers() const { return vertexBuffers_; }

    /// Return number of vertex buffers.
    /// @property
    unsigned GetNumVertexBuffers() const { return vertexBuffers_.size(); }

    /// Return vertex buffer by index.
    /// @property{get_vertexBuffers}
    VertexBuffer* GetVertexBuffer(unsigned index) const;

    /// Return the index buffer.
    /// @property
    IndexBuffer* GetIndexBuffer() const { return indexBuffer_; }

    /// Return primitive type.
    /// @property
    PrimitiveType GetPrimitiveType() const { return primitiveType_; }

    /// Return start index.
    /// @property
    unsigned GetIndexStart() const { return indexStart_; }

    /// Return number of indices.
    /// @property
    unsigned GetIndexCount() const { return indexCount_; }

    /// Return first used vertex.
    /// @property
    unsigned GetVertexStart() const { return vertexStart_; }

    /// Return number of used vertices.
    /// @property
    unsigned GetVertexCount() const { return vertexCount_; }

    /// Return LOD distance.
    /// @property
    float GetLodDistance() const { return lodDistance_; }

    /// Return index or vertex count depending on whether the index buffer is used.
    unsigned GetEffectiveIndexCount() const { return indexBuffer_ ? indexCount_ : vertexCount_; }

    /// Return number of primitives.
    unsigned GetPrimitiveCount() const;

    /// Return raw vertex and index data for CPU operations, or null pointers if not available. Will return data of the first vertex buffer if override data not set.
    void GetRawData(const unsigned char*& vertexData, unsigned& vertexSize, const unsigned char*& indexData, unsigned& indexSize, const ea::vector<VertexElement>*& elements) const;
    /// Return raw vertex and index data for CPU operations, or null pointers if not available. Will return data of the first vertex buffer if override data not set.
    void GetRawDataShared(ea::shared_array<unsigned char>& vertexData, unsigned& vertexSize, ea::shared_array<unsigned char>& indexData,
        unsigned& indexSize, const ea::vector<VertexElement>*& elements) const;
    /// Append the transformed positions and the triangle indices of the draw range. Requires raw data to be set.
    /// Do nothing if the positions are not the first vertex element or if there is no index data.
    void AppendTriangles(const Matrix3x4& transform, ea::vector<Vector3>& vertices, ea::vector<int>& indicesOut) const;
    /// Return ray hit distance or infinity if no hit. Requires raw data to be set. Optionally return hit normal and hit uv coordinates at intersect point.
    float GetHitDistance(const Ray& ray, Vector3* outNormal = nullptr, Vector2* outUV = nullptr) const;
    /// Return whether or not the ray is inside geometry.
    bool IsInside(const Ray& ray) const;

    /// Return whether has empty draw range.
    /// @property
    bool IsEmpty() const { return indexCount_ == 0 && vertexCount_ == 0; }

    /// Return whether the geometry can be rendered using instancing buffer.
    bool IsInstanced(GeometryType geometryType) const
    {
        return (geometryType == GEOM_STATIC || geometryType == GEOM_INSTANCED)
            && indexBuffer_ != nullptr;
    }

    /// Return whether the geometry uses headless buffers.
    bool IsHeadless() const { return isHeadless_; }

private:
    /// Recalculate hash. Shall be save to call from multiple threads as long as the object is not changing.
    unsigned RecalculatePipelineStateHash() const override;

    /// Update "headless" status.
    void UpdateHeadlessStatus();

    /// Vertex buffers.
    ea::vector<SharedPtr<VertexBuffer> > vertexBuffers_;
    /// Vertex buffers dependencies.
    ea::vector<PipelineStateSubscription> vertexBuffersDependencies_;
    /// Index buffer.
    SharedPtr<IndexBuffer> indexBuffer_;
    /// Index buffer dependency.
    PipelineStateSubscription indexBufferDependency_;
    /// Primitive type.
    PrimitiveType primitiveType_;
    /// Start index.
    unsigned indexStart_;
    /// Number of indices.
    unsigned indexCount_;
    /// First used vertex.
    unsigned vertexStart_;
    /// Number of used vertices.
    unsigned vertexCount_;
    /// LOD distance.
    float lodDistance_;
    /// Raw vertex data elements.
    ea::vector<VertexElement> rawElements_;
    /// Raw vertex data override.
    ea::shared_array<unsigned char> rawVertexData_;
    /// Raw index data override.
    ea::shared_array<unsigned char> rawIndexData_;
    /// Raw vertex data override size.
    unsigned rawVertexSize_;
    /// Raw index data override size.
    unsigned rawIndexSize_;
    /// Whether the geometry uses headless buffers.
    bool isHeadless_{};
};

}
