// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#include "Urho3D/Precompiled.h"

#include "Urho3D/Physics/PredictedKinematicController.h"

#ifdef URHO3D_NETWORK
    #include "Urho3D/Core/Context.h"
    #include "Urho3D/Physics/KinematicCharacterController.h"
    #include "Urho3D/Physics/PhysicsWorld.h"
    #include "Urho3D/Scene/Node.h"
    #include "Urho3D/Scene/Scene.h"

namespace Urho3D
{

PredictedKinematicController::PredictedKinematicController(Context* context)
    : PredictedKinematicControllerBase(context)
{
}

PredictedKinematicController::~PredictedKinematicController()
{
}

void PredictedKinematicController::RegisterObject(Context* context)
{
    context->AddFactoryReflection<PredictedKinematicController>(Category_Network);
}

Component* PredictedKinematicController::FindPhysicsWorld(Scene* scene) const
{
    return scene->GetComponent<PhysicsWorld>();
}

float PredictedKinematicController::GetPhysicsTimeStep() const
{
    return 1.0f / static_cast<PhysicsWorld*>(GetPhysicsWorldComponent())->GetFps();
}

Component* PredictedKinematicController::FindCharacterController(Node* node) const
{
    return node->GetDerivedComponent<KinematicCharacterController>();
}

void PredictedKinematicController::SetWalkIncrement(const Vector3& walkIncrement)
{
    GetController()->SetWalkIncrement(walkIncrement);
}

bool PredictedKinematicController::IsOnGround() const
{
    return GetController()->OnGround();
}

void PredictedKinematicController::Jump()
{
    GetController()->Jump();
}

Vector3 PredictedKinematicController::GetRawPosition() const
{
    return GetController()->GetRawPosition();
}

void PredictedKinematicController::AdjustRawPosition(const Vector3& offset, float smoothingConstant)
{
    GetController()->AdjustRawPosition(offset, smoothingConstant);
}

void PredictedKinematicController::DisableGravity()
{
    GetController()->SetGravity(Vector3::ZERO);
}

KinematicCharacterController* PredictedKinematicController::GetController() const
{
    return static_cast<KinematicCharacterController*>(GetControllerComponent());
}

} // namespace Urho3D
#endif
