// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#include "Urho3D/Precompiled.h"

#include "Urho3D/Replica/TickSynchronizer.h"

#include "Urho3D/Core/CoreEvents.h"
#include "Urho3D/IO/Log.h"
#include "Urho3D/Scene/Scene.h"
#include "Urho3D/Scene/SceneEvents.h"
#include "Urho3D/Scene/ScenePhysicsEvents.h"

namespace Urho3D
{

TickSynchronizer::TickSynchronizer(unsigned leaderFrequency, bool isServer)
    : leaderFrequency_(leaderFrequency)
    , isServer_(isServer)
    , followerFrequency_(leaderFrequency)
{
}

void TickSynchronizer::SetFollowerFrequency(unsigned followerFrequency)
{
    const unsigned maxFollowerTicks = ea::max(1u, followerFrequency / leaderFrequency_);
    followerFrequency_ = leaderFrequency_ * maxFollowerTicks;

    if (followerFrequency_ != followerFrequency)
    {
        URHO3D_LOGWARNING(
            "Cannot synchronize follower clock at {} FPS with leading clock at {} FPS. {} FPS is used.",
            followerFrequency, leaderFrequency_, followerFrequency_);
    }
}

unsigned TickSynchronizer::Synchronize(float overtime)
{
    const unsigned maxFollowerTicks = followerFrequency_ / leaderFrequency_;
    if (isServer_)
    {
        numPendingFollowerTicks_ = maxFollowerTicks;
        numFollowerTicks_ = maxFollowerTicks;
        timeAccumulator_ = 0.0f;
        return 0;
    }
    else
    {
        const unsigned followerTicksDebt = numFollowerTicks_ != 0 ? maxFollowerTicks - numFollowerTicks_ : 0;

        numPendingFollowerTicks_ = followerTicksDebt + 1;
        numFollowerTicks_ = 1;
        timeAccumulator_ = overtime;
        NormalizeOnClient();

        return followerTicksDebt;
    }
}

void TickSynchronizer::Update(float timeStep)
{
    numPendingFollowerTicks_ = 0;
    if (!isServer_)
    {
        timeAccumulator_ += timeStep;
        NormalizeOnClient();
    }
}

void TickSynchronizer::NormalizeOnClient()
{
    const float fixedTimeStep = 1.0f / followerFrequency_;
    while (timeAccumulator_ >= fixedTimeStep)
    {
        timeAccumulator_ -= fixedTimeStep;
        ++numPendingFollowerTicks_;
        ++numFollowerTicks_;
    }

    const unsigned maxFollowerTicks = followerFrequency_ / leaderFrequency_;
    if (numFollowerTicks_ > maxFollowerTicks)
    {
        const unsigned extraFollowerTicks = numFollowerTicks_ - maxFollowerTicks;
        numPendingFollowerTicks_ -= extraFollowerTicks;
        numFollowerTicks_ -= extraFollowerTicks;
    }
}

SceneUpdateSynchronizer::SceneUpdateSynchronizer(Scene* scene, const Params& params)
    : Object(scene->GetContext())
    , params_(params)
    , sync_(params_.networkFrequency_, params_.isServer_)
    , scene_(scene)
{
    sync_.SetFollowerFrequency(params_.networkFrequency_);

    if (params_.isServer_)
    {
        scene_->SetManualUpdate(true);
        SubscribeToEvent(E_UPDATE, &SceneUpdateSynchronizer::UpdateSceneOnServer);
    }

    using namespace PhysicsSyncSetup;
    VariantMap& eventData = scene->GetEventDataMap();
    eventData[P_ENABLE] = true;
    eventData[P_SERVER] = params_.isServer_;
    scene->SendEvent(E_PHYSICSSYNCSETUP, eventData);

    SubscribeToEvent(scene, E_SCENESUBSYSTEMUPDATE, &SceneUpdateSynchronizer::UpdatePhysics);
}

SceneUpdateSynchronizer::~SceneUpdateSynchronizer()
{
    if (scene_)
        scene_->SetManualUpdate(false);

    if (scene_)
    {
        using namespace PhysicsSyncSetup;
        VariantMap& eventData = scene_->GetEventDataMap();
        eventData[P_ENABLE] = false;
        scene_->SendEvent(E_PHYSICSSYNCSETUP, eventData);
    }
}

void SceneUpdateSynchronizer::Synchronize(NetworkFrame networkFrame, float overtime)
{
    UpdateFollowerFrequency();

    const unsigned synchronizedTick = sync_.Synchronize(overtime);
    synchronizedNetworkFrame_ = NetworkFrameSync{networkFrame, synchronizedTick};
}

void SceneUpdateSynchronizer::Update(float timeStep)
{
    UpdateFollowerFrequency();

    sync_.Update(timeStep);
}

void SceneUpdateSynchronizer::UpdateFollowerFrequency()
{
    if (scene_)
    {
        using namespace PhysicsSyncFrequency;
        VariantMap& eventData = scene_->GetEventDataMap();
        scene_->SendEvent(E_PHYSICSSYNCFREQUENCY, eventData);
        if (const unsigned fps = eventData[P_FPS].GetUInt())
            sync_.SetFollowerFrequency(fps);
    }
}

void SceneUpdateSynchronizer::UpdateSceneOnServer()
{
    if (!scene_)
        return;

    const float fixedTimeStep = 1.0f / sync_.GetFollowerFrequency();
    const unsigned numSteps = sync_.GetPendingFollowerTicks();
    if (numSteps != 0 || params_.allowZeroUpdatesOnServer_)
        scene_->Update(numSteps * fixedTimeStep);
}

void SceneUpdateSynchronizer::UpdatePhysics()
{
    if (scene_)
    {
        using namespace PhysicsSyncUpdate;
        VariantMap& eventData = scene_->GetEventDataMap();
        eventData[P_NUMSTEPS] = sync_.GetPendingFollowerTicks();
        eventData[P_TIMESTEP] = 1.0f / sync_.GetFollowerFrequency();
        eventData[P_ACCUMULATEDTIME] = sync_.GetFollowerAccumulatedTime();
        eventData[P_SYNC] = static_cast<void*>(&synchronizedNetworkFrame_);
        scene_->SendEvent(E_PHYSICSSYNCUPDATE, eventData);
        synchronizedNetworkFrame_ = ea::nullopt;
    }
}

}
