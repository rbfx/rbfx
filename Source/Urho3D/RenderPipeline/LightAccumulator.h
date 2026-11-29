// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#pragma once

#include "Urho3D/Graphics/Light.h"
#include "Urho3D/Math/SphericalHarmonics.h"
#include "Urho3D/Scene/Node.h"

#include <EASTL/fixed_vector.h>
#include <cassert>
#include <EASTL/sort.h>

namespace Urho3D
{

struct ReflectionProbeData;

/// Light parameters needed to calculate SH lighting.
struct LightDataForAccumulator
{
    Color color_;
    Vector3 position_;
    Vector3 direction_;
    LightType lightType_{};
    float range_{};
    float spotCutoff_{};
    float inverseSpotCutoff_{};

    LightDataForAccumulator() = default;

    /// Construct from light.
    explicit LightDataForAccumulator(Light* light)
        : color_(light->GetEffectiveColor().GammaToLinear())
        , position_(light->GetNode()->GetWorldPosition())
        , direction_(-light->GetNode()->GetWorldDirection()) // negate because we need direction _to_ light
        , lightType_(light->GetLightType())
        , range_(light->GetRange())
    {
        const auto cutoffParams = light->GetCutoffParams();
        spotCutoff_ = cutoffParams.first;
        inverseSpotCutoff_ = cutoffParams.second;
    }

    /// Return normalized direction and inverted normalized distance to light for given point in world.
    ea::pair<Vector3, float> GetDirectionToLight(const Vector3& worldPos) const
    {
        if (lightType_ == LIGHT_DIRECTIONAL)
            return { direction_, 1.0f };
        else
        {
            const Vector3 lightVector = position_ - worldPos;
            const float distance = lightVector.Length();
            if (distance > M_EPSILON)
                return { lightVector / distance, ea::max(0.0f, 1.0f - distance / range_) };
            else
                return { Vector3::RIGHT, 1.0f };
        }
    }

    /// Return direction-based spot attenuation.
    float GetSpotAttenuation(const Vector3& worldDir) const
    {
        const float spotAngle = direction_.DotProduct(worldDir);
        return Clamp((spotAngle - spotCutoff_) * inverseSpotCutoff_, 0.0f, 1.0f);
    }

    /// Return lighting at the point as SH.
    SphericalHarmonicsDot9 GetLightingAtPoint(const Vector3& worldPos) const
    {
        const auto pair = GetDirectionToLight(worldPos);
        const Vector3 dirToLight = pair.first;
        const float distanceAttenuation = pair.second * pair.second;
        const float spotAttenuation = GetSpotAttenuation(dirToLight);
        const SphericalHarmonicsColor9 sh{ dirToLight, color_.ToVector3() };
        return SphericalHarmonicsDot9{ sh } * static_cast<float>(M_PI * distanceAttenuation * spotAttenuation);
    }
};

/// Common parameters for light accumulation.
struct LightAccumulatorContext
{
    unsigned maxVertexLights_{ 4 };
    unsigned maxPixelLights_{ 1 };
    /// Array of lights to be indexed.
    const ea::vector<LightDataForAccumulator>* lights_;
};

/// Accumulated light for forward rendering.
struct LightAccumulator
{
    /// Hints used for small buffer optimization
    /// @{
    static const unsigned MaxPixelLights = 4;
    static const unsigned MaxVertexLights = 4;
    static const unsigned NumElements = ea::max(MaxPixelLights + 1, 4u) + MaxVertexLights;
    /// @}

    using LightData = ea::pair<float, unsigned>;
    using LightContainer = ea::fixed_vector<LightData, NumElements>;
    using VertexLightContainer = ea::array<unsigned, MaxVertexLights>;

    /// Reset lights.
    void ResetLights()
    {
        lights_.clear();
        firstVertexLight_ = 0;
        numImportantLights_ = 0;
        numAutoLights_ = 0;
        vertexLightsHash_ = 0;
    }

    /// Accumulate light.
    void AccumulateLight(const LightAccumulatorContext& ctx,
        Drawable* geometry, LightImportance lightImportance, unsigned lightIndex, float penalty)
    {
        assert(vertexLightsHash_ == 0);
        if (lightImportance == LI_IMPORTANT)
            ++numImportantLights_;
        else if (lightImportance == LI_AUTO)
            ++numAutoLights_;

        // Add new light
        const auto lessPenalty = [&](const LightData& pair) { return penalty <= pair.first; };
        auto iter = ea::find_if(lights_.begin(), lights_.end(), lessPenalty);
        lights_.emplace(iter, penalty, lightIndex);

        // First N important plus automatic lights are per-pixel
        firstVertexLight_ = ea::max(numImportantLights_,
            ea::min(numImportantLights_ + numAutoLights_, ctx.maxPixelLights_));

        // If too many lights, drop the least important one
        const unsigned maxLights = ctx.maxVertexLights_ + firstVertexLight_;
        if (lights_.size() > maxLights)
        {
            const LightDataForAccumulator& lightData = (*ctx.lights_)[lights_.back().second];
            const Vector3 samplePosition = geometry->GetWorldBoundingBox().Center();
            sphericalHarmonics_ += lightData.GetLightingAtPoint(samplePosition);
            lights_.pop_back();
        }
    }

    /// Cook light if necessary.
    void Cook()
    {
        if (vertexLightsHash_)
            return;

        const unsigned numLights = lights_.size();
        const auto compareIndex = [](const LightData& lhs, const LightData& rhs) { return lhs.second < rhs.second; };
        if (firstVertexLight_ < numLights)
            ea::sort(lights_.begin() + firstVertexLight_, lights_.end(), compareIndex);

        for (unsigned i = firstVertexLight_; i < numLights; ++i)
            CombineHash(vertexLightsHash_, (lights_[i].second + 1) * 2654435761);
        vertexLightsHash_ += !vertexLightsHash_;
    }

    /// Return light info, valid after cooking
    /// @{
    VertexLightContainer GetVertexLights() const
    {
        VertexLightContainer vertexLights;
        for (unsigned i = 0; i < 4; ++i)
        {
            const unsigned index = i + firstVertexLight_;
            vertexLights[i] = index < lights_.size() ? lights_.at(index).second : M_MAX_UNSIGNED;
        }
        return vertexLights;
    }

    ea::span<const LightData> GetPixelLights() const
    {
        return { lights_.data(), ea::min(static_cast<unsigned>(lights_.size()), firstVertexLight_) };
    }

    unsigned GetVertexLightsHash() const { return vertexLightsHash_; }
    /// @}

    /// Accumulated SH lights and ambient light.
    SphericalHarmonicsDot9 sphericalHarmonics_;
    /// Reflection probe.
    ea::array<const ReflectionProbeData*, 2> reflectionProbes_{};
    float reflectionProbesBlendFactor_{};

private:
    /// Container with per-pixel and per-vertex lights.
    LightContainer lights_;

    unsigned numImportantLights_{};
    unsigned numAutoLights_{};
    unsigned firstVertexLight_{};

    /// Hash of vertex lights. Non-zero.
    unsigned vertexLightsHash_{};
};

}
