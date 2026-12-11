// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#pragma once

#ifdef URHO3D_NETWORK

#include "Urho3D/Replica/PredictedKinematicControllerBase.h"

namespace Urho3D
{

class KinematicCharacterController;

/// Replicated kinematic controller of the player that uses KinematicCharacterController.
class URHO3D_API PredictedKinematicController : public PredictedKinematicControllerBase
{
    URHO3D_OBJECT(PredictedKinematicController, PredictedKinematicControllerBase);

public:
    explicit PredictedKinematicController(Context* context);
    ~PredictedKinematicController() override;

    static void RegisterObject(Context* context);

protected:
    /// Implement PredictedKinematicControllerBase.
    /// @{
    Component* FindPhysicsWorld(Scene* scene) const override;
    float GetPhysicsTimeStep() const override;
    Component* FindCharacterController(Node* node) const override;
    void SetWalkIncrement(const Vector3& walkIncrement) override;
    bool IsOnGround() const override;
    void Jump() override;
    Vector3 GetRawPosition() const override;
    void AdjustRawPosition(const Vector3& offset, float smoothingConstant) override;
    void DisableGravity() override;
    /// @}

private:
    KinematicCharacterController* GetController() const;
};

} // namespace Urho3D

#endif
