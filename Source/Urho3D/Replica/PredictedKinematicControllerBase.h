// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#pragma once

#ifdef URHO3D_NETWORK

#include "Urho3D/Replica/BaseFeedbackBehavior.h"

#include <EASTL/optional.h>

namespace Urho3D
{

class ReplicatedTransform;

/// Input frame of predicted kinematic controller.
struct PredictedKinematicControllerFrame
{
    Vector3 walkVelocity_;
    Quaternion rotation_;
    bool needJump_{};

    /// Client only: body position in the beginning of the frame.
    DoubleVector3 startPosition_;
};

/// Common logic of the kinematic controller of the player replicated over network.
/// Input will be silently ignored if the client is not allowed to send it.
/// A physics implementation overrides the functions that access the physics.
class URHO3D_API PredictedKinematicControllerBase : public BaseFeedbackBehavior<PredictedKinematicControllerFrame>
{
    URHO3D_OBJECT(PredictedKinematicControllerBase, BaseFeedbackBehavior<PredictedKinematicControllerFrame>);

public:
    explicit PredictedKinematicControllerBase(Context* context);
    ~PredictedKinematicControllerBase() override;

    /// Set desired walk velocity on the owner client.
    void SetWalkVelocity(const Vector3& velocity);
    /// Set whether to jump on the next update. Automatically reset on jump.
    void SetJump();

    /// Return whether the behavior is properly connected to components.
    bool IsConnectedToComponents() const { return physicsWorld_ && replicatedTransform_ && kinematicController_; }
    bool IsConnectedToStandaloneComponents() const { return physicsWorld_ && kinematicController_; }

    /// Return effective current velocity of the controller.
    /// Available for all three modes: server, replicating client and owner client.
    /// Velocity is synchronized between server and replicating client,
    /// but is not synchronized for owner client.
    const Vector3& GetVelocity() const { return effectiveVelocity_; }

    /// Implementation of NetworkObject
    /// @{
    void InitializeStandalone() override;
    void InitializeOnServer() override;
    void InitializeFromSnapshot(NetworkFrame frame, Deserializer& src, bool isOwned) override;

    void InterpolateState(float replicaTimeStep, float inputTimeStep, const NetworkTime& replicaTime,
        const NetworkTime& inputTime) override;
    /// @}

protected:
    /// Implement Component.
    void OnSceneSet(Scene* previousScene, Scene* scene) override;

    /// Implement BaseFeedbackBehavior.
    /// @{
    void OnServerFrameBegin(NetworkFrame serverFrame) override;
    void ApplyPayload(const PredictedKinematicControllerFrame& payload) override;
    void WritePayload(const PredictedKinematicControllerFrame& payload, Serializer& dest) const override;
    void ReadPayload(PredictedKinematicControllerFrame& payload, Deserializer& src) const override;
    /// @}

    /// Physics access. The functions of the controller are called only if the components are found.
    /// @{
    /// Return the physics world component. It sends E_PHYSICSPRESTEP.
    virtual Component* FindPhysicsWorld(Scene* scene) const = 0;
    virtual float GetPhysicsTimeStep() const = 0;
    virtual Component* FindCharacterController(Node* node) const = 0;
    virtual void SetWalkIncrement(const Vector3& walkIncrement) = 0;
    virtual bool IsOnGround() const = 0;
    virtual void Jump() = 0;
    virtual Vector3 GetRawPosition() const = 0;
    virtual void AdjustRawPosition(const Vector3& offset, float smoothingConstant) = 0;
    virtual void DisableGravity() = 0;
    /// @}

    Component* GetPhysicsWorldComponent() const { return physicsWorld_; }
    Component* GetControllerComponent() const { return kinematicController_; }

private:
    void InitializeCommon();

    void OnPhysicsSynchronizedOnClient(NetworkFrame frame);
    void CheckAndCorrectController(NetworkFrame frame);
    bool AdjustConfirmedFrame(NetworkFrame confirmedFrame, const PredictedKinematicControllerFrame& nextInput);
    void ApplyActionsOnClient();
    void UpdateEffectiveVelocity(float timeStep);

    WeakPtr<ReplicatedTransform> replicatedTransform_;
    WeakPtr<Component> kinematicController_;
    WeakPtr<Component> physicsWorld_;

    DoubleVector3 previousPosition_;
    Vector3 effectiveVelocity_;

    float networkStepTime_{};
    float physicsStepTime_{};

    struct ClientData
    {
        PredictedKinematicControllerFrame currentFrameData_;

        ea::optional<NetworkFrame> latestConfirmedFrame_;
        ea::optional<NetworkFrame> latestAffectedFrame_;
    } client_;
};

} // namespace Urho3D

#endif
