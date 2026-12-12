// Copyright (c) 2021-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#pragma once

#include "Urho3D/Particles/Nodes/ApplyForce.h"
#include "Urho3D/Scene/ScenePhysicsEvents.h"
#include "Urho3D/Scene/Node.h"
#include "Urho3D/Math/Ray.h"
#include "Urho3D/Scene/Scene.h"

namespace Urho3D
{
class ParticleGraphSystem;

namespace ParticleGraphNodes
{

class BounceInstance final : public Bounce::InstanceBase
{
public:
    void operator()(const UpdateContext& context, unsigned numParticles, const SparseSpan<Vector3>& pin0,
        const SparseSpan<Vector3>& pin1, const SparseSpan<Vector3>& pin2, const SparseSpan<Vector3>& pin3)
    {
        using namespace ParticleBounce;
        auto bounce = static_cast<Bounce*>(GetGraphNode());
        Scene* scene = GetScene();
        // Nested events use deeper maps, so the keys that do not change stay valid for all particles.
        VariantMap& eventData = scene->GetEventDataMap();
        eventData[P_NODE] = GetNode();
        eventData[P_TIMESTEP] = context.timeStep_;
        eventData[P_BOUNCEFACTOR] = bounce->GetBounceFactor();
        eventData[P_DAMPEN] = bounce->GetDampen();
        for (unsigned i = 0; i < numParticles; ++i)
        {
            pin2[i] = pin0[i];
            pin3[i] = pin1[i];

            eventData[P_POSITION] = pin2[i];
            eventData[P_VELOCITY] = pin3[i];
            eventData[P_HANDLED] = false;
            scene->SendEvent(E_PARTICLEBOUNCE, eventData);

            if (eventData[P_HANDLED].GetBool())
            {
                pin2[i] = eventData[P_POSITION].GetVector3();
                pin3[i] = eventData[P_VELOCITY].GetVector3();
            }
            else
                pin2[i] += pin3[i] * context.timeStep_;
        }
    }
};

} // namespace ParticleGraphNodes

} // namespace Urho3D
