// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#include "Urho3D/Precompiled.h"

#include "Urho3D/Replica/PredictedKinematicControllerBase.h"

#include "Urho3D/Core/Context.h"
#include "Urho3D/Core/CoreEvents.h"
#include "Urho3D/Network/NetworkEvents.h"
#include "Urho3D/Physics/PhysicsEvents.h"
#include "Urho3D/Physics/PhysicsWorldBase.h"
#include "Urho3D/Replica/NetworkSettingsConsts.h"
#include "Urho3D/Replica/ReplicatedTransform.h"
#include "Urho3D/Scene/Node.h"
#include "Urho3D/Scene/Scene.h"

namespace Urho3D
{

PredictedKinematicControllerBase::PredictedKinematicControllerBase(Context* context)
    : BaseFeedbackBehavior<PredictedKinematicControllerFrame>(context, CallbackMask)
{
}

PredictedKinematicControllerBase::~PredictedKinematicControllerBase()
{
}

void PredictedKinematicControllerBase::SetWalkVelocity(const Vector3& velocity)
{
    client_.currentFrameData_.walkVelocity_ = velocity;
}

void PredictedKinematicControllerBase::SetJump()
{
    client_.currentFrameData_.needJump_ = true;
}

void PredictedKinematicControllerBase::InitializeStandalone()
{
    InitializeCommon();
    if (!IsConnectedToStandaloneComponents())
        return;

    BaseClassName::InitializeStandalone();

    SubscribeToEvent(GetScene(), E_PHYSICSPRESTEP, [this](VariantMap& eventData)
    {
        if (eventData[PhysicsPreStep::P_WORLD].GetPtr() != physicsWorld_)
            return;
        UpdateEffectiveVelocity(physicsStepTime_);
        ApplyActionsOnClient();
    });
}

void PredictedKinematicControllerBase::InitializeOnServer()
{
    InitializeCommon();
    if (!IsConnectedToComponents())
        return;

    BaseClassName::InitializeOnServer();
}

void PredictedKinematicControllerBase::InitializeFromSnapshot(NetworkFrame frame, Deserializer& src, bool isOwned)
{
    InitializeCommon();
    if (!IsConnectedToComponents())
        return;

    BaseClassName::InitializeFromSnapshot(frame, src, isOwned);

    if (isOwned)
    {
        replicatedTransform_->SetPositionTrackOnly(true);

        SubscribeToEvent(GetScene(), E_PHYSICSPRESTEP, [this](VariantMap& eventData)
        {
            if (eventData[PhysicsPreStep::P_WORLD].GetPtr() != physicsWorld_)
                return;
            const Variant& networkFrame = eventData[PhysicsPreStep::P_NETWORKFRAME];
            if (!networkFrame.IsEmpty())
                OnPhysicsSynchronizedOnClient(static_cast<NetworkFrame>(networkFrame.GetInt64()));
        });
    }
    else
        DisableGravity();
}

void PredictedKinematicControllerBase::InterpolateState(
    float replicaTimeStep, float inputTimeStep, const NetworkTime& replicaTime, const NetworkTime& inputTime)
{
    if (!IsConnectedToComponents())
        return;

    BaseClassName::InterpolateState(replicaTimeStep, inputTimeStep, replicaTime, inputTime);

    NetworkObject* networkObject = GetNetworkObject();
    if (!networkObject->IsOwnedByThisClient())
    {
        // Get velocity without interpolation within frame
        ReplicationManager* replicationManager = networkObject->GetReplicationManager();
        const float derivativeTimeStep = 1.0f / replicationManager->GetUpdateFrequency();
        const auto positionAndVelocity = replicatedTransform_->SampleTemporalPosition(NetworkTime{replicaTime.Frame()});
        effectiveVelocity_ = positionAndVelocity.derivative_.Cast<Vector3>() * derivativeTimeStep;
    }
}

void PredictedKinematicControllerBase::InitializeCommon()
{
    UnsubscribeFromEvent(E_PHYSICSPRESTEP);

    replicatedTransform_ = node_->GetDerivedComponent<ReplicatedTransform>();
    kinematicController_ = FindCharacterController(node_);

    Scene* scene = node_->GetScene();
    previousPosition_ = scene->ToAbsoluteWorldPosition(node_->GetWorldPosition());

    physicsWorld_ = scene->GetDerivedComponent<PhysicsWorldBase>();
    physicsStepTime_ = physicsWorld_ ? 1.0f / physicsWorld_->GetFps() : 0.0f;

    NetworkObject* networkObject = GetNetworkObject();
    const auto replicationManager = networkObject->GetReplicationManager();
    networkStepTime_ = 1.0f / replicationManager->GetUpdateFrequency();
}

void PredictedKinematicControllerBase::OnSceneSet(Scene* previousScene, Scene* scene)
{
    BaseClassName::OnSceneSet(previousScene, scene);

    // The physics world of the old scene can continue to send events. Stop them.
    if (!scene)
        UnsubscribeFromEvent(E_PHYSICSPRESTEP);
}

void PredictedKinematicControllerBase::OnServerFrameBegin(NetworkFrame serverFrame)
{
    if (!GetScene() || !IsConnectedToComponents())
        return;

    UpdateEffectiveVelocity(networkStepTime_);

    BaseClassName::OnServerFrameBegin(serverFrame);
}

void PredictedKinematicControllerBase::OnPhysicsSynchronizedOnClient(NetworkFrame frame)
{
    if (!GetScene() || !IsConnectedToComponents())
        return;

    CheckAndCorrectController(frame);

    client_.currentFrameData_.startPosition_ =
        GetScene()->ToAbsoluteWorldPosition(GetRawPosition());
    client_.currentFrameData_.rotation_ = node_->GetWorldRotation();
    CreateFrameOnClient(frame, client_.currentFrameData_);

    ApplyActionsOnClient();
    UpdateEffectiveVelocity(networkStepTime_);
}

void PredictedKinematicControllerBase::ApplyActionsOnClient()
{
    SetWalkIncrement(client_.currentFrameData_.walkVelocity_ * physicsStepTime_);
    if (client_.currentFrameData_.needJump_ && IsOnGround())
        Jump();
    client_.currentFrameData_.needJump_ = false;
}

void PredictedKinematicControllerBase::UpdateEffectiveVelocity(float timeStep)
{
    Scene* scene = GetScene();
    if (!scene)
        return;

    const DoubleVector3 currentPosition = scene->ToAbsoluteWorldPosition(node_->GetWorldPosition());
    effectiveVelocity_ = (currentPosition - previousPosition_).Cast<Vector3>() / timeStep;
    previousPosition_ = currentPosition;
}

void PredictedKinematicControllerBase::CheckAndCorrectController(NetworkFrame frame)
{
    // Skip if not ready
    const auto latestConfirmedFrame = replicatedTransform_->GetLatestFrame();
    if (!HasFramesOnClient() || !latestConfirmedFrame)
        return;

    // Apply only latest confirmed state only once.
    if (client_.latestConfirmedFrame_ && *client_.latestConfirmedFrame_ == *latestConfirmedFrame)
        return;

    // Avoid re-adjusting affected frames to stabilize behavior.
    if (client_.latestAffectedFrame_ && (*latestConfirmedFrame <= *client_.latestAffectedFrame_))
        return;

    // Skip if cannot find matching input frame for whatever reason
    const auto* nextInputFrame = FindFrameOnClient(*latestConfirmedFrame + 1);
    if (!nextInputFrame)
        return;

    if (AdjustConfirmedFrame(*latestConfirmedFrame, *nextInputFrame))
        client_.latestAffectedFrame_ = frame;
    client_.latestConfirmedFrame_ = *latestConfirmedFrame;
}

bool PredictedKinematicControllerBase::AdjustConfirmedFrame(
    NetworkFrame confirmedFrame, const PredictedKinematicControllerFrame& nextInput)
{
    const float movementThreshold = replicatedTransform_->GetMovementThreshold();
    const float smoothingConstant = replicatedTransform_->GetSmoothingConstant();

    const auto confirmedPosition = replicatedTransform_->GetTemporalPosition(confirmedFrame);
    URHO3D_ASSERT(confirmedPosition);

    const Vector3 offset = (confirmedPosition->value_ - nextInput.startPosition_).Cast<Vector3>();
    if (!offset.Equals(Vector3::ZERO, movementThreshold))
    {
        AdjustRawPosition(offset, smoothingConstant);
        return true;
    }
    return false;
}

void PredictedKinematicControllerBase::ApplyPayload(const PredictedKinematicControllerFrame& payload)
{
    if (!IsConnectedToComponents())
        return;

    node_->SetWorldRotation(payload.rotation_);
    SetWalkIncrement(payload.walkVelocity_ * physicsStepTime_);
    if (payload.needJump_ && IsOnGround())
        Jump();
}

void PredictedKinematicControllerBase::WritePayload(
    const PredictedKinematicControllerFrame& payload, Serializer& dest) const
{
    dest.WriteVector3(payload.walkVelocity_);
    dest.WriteBool(payload.needJump_);
    dest.WriteQuaternion(payload.rotation_);
}

void PredictedKinematicControllerBase::ReadPayload(PredictedKinematicControllerFrame& payload, Deserializer& src) const
{
    payload.walkVelocity_ = src.ReadVector3();
    payload.needJump_ = src.ReadBool();
    payload.rotation_ = src.ReadQuaternion();
}

} // namespace Urho3D
