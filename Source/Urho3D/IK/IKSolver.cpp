// Copyright (c) 2022-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#include "Urho3D/Precompiled.h"

#include "Urho3D/IK/IKSolver.h"

#include "Urho3D/Core/Context.h"
#include "Urho3D/Graphics/AnimatedModel.h"
#include "Urho3D/Graphics/AnimationController.h"
#include "Urho3D/IK/IKEvents.h"
#include "Urho3D/IO/Log.h"
#include "Urho3D/Scene/Node.h"
#include "Urho3D/Scene/Scene.h"

namespace Urho3D
{

IKSolver::IKSolver(Context* context)
    : LogicComponent(context)
{
    SetUpdateEventMask(USE_POSTUPDATE | USE_WORLDORIGINUPDATE);
}

IKSolver::~IKSolver()
{
}

void IKSolver::RegisterObject(Context* context)
{
    context->AddFactoryReflection<IKSolver>(Category_IK);

    URHO3D_ACTION_STATIC_LABEL("Set as origin", MarkSolversDirty,
        "Set current pose as original one. AnimatedModel skeleton is used if present.");

    URHO3D_ACCESSOR_ATTRIBUTE("Is Enabled", IsEnabled, SetEnabled, bool, true, AM_DEFAULT);
    URHO3D_ATTRIBUTE("Solve when Paused", bool, solveWhenPaused_, false, AM_DEFAULT);
    URHO3D_ATTRIBUTE("Solve from Original", bool, solveFromOriginal_, true, AM_DEFAULT);
    URHO3D_ATTRIBUTE("Continuous Rotation", bool, settings_.continuousRotations_, false, AM_DEFAULT);

    URHO3D_ATTRIBUTE("Weight", float, settings_.weight_, 1.0f, AM_DEFAULT);
    URHO3D_ATTRIBUTE("Weight: Arm", float, settings_.weightArm_, 1.0f, AM_DEFAULT);
    URHO3D_ATTRIBUTE("Weight: Leg", float, settings_.weightLeg_, 1.0f, AM_DEFAULT);
    URHO3D_ATTRIBUTE("Weight: Limb", float, settings_.weightLimb_, 1.0f, AM_DEFAULT);
    URHO3D_ATTRIBUTE("Weight: Spine", float, settings_.weightSpine_, 1.0f, AM_DEFAULT);
    URHO3D_ATTRIBUTE("Weight: Head", float, settings_.weightHead_, 1.0f, AM_DEFAULT);
    URHO3D_ATTRIBUTE("Weight: Chain", float, settings_.weightChain_, 1.0f, AM_DEFAULT);
    URHO3D_ATTRIBUTE("Weight: Identity", float, settings_.weightIdentity_, 1.0f, AM_DEFAULT);
    URHO3D_ATTRIBUTE("Weight: Rotate To", float, settings_.weightRotateTo_, 1.0f, AM_DEFAULT);
}

void IKSolver::OnNodeSet(Node* previousNode, Node* currentNode)
{
    if (previousNode)
    {
        if (auto solver = previousNode->GetComponent<IKSolver>())
            solver->MarkSolversDirty();
    }
    if (currentNode)
    {
        if (auto solver = currentNode->GetComponent<IKSolver>())
            solver->MarkSolversDirty();
    }
}

void IKSolver::PostUpdate(float timeStep)
{
    if (!node_)
        return;

    auto scene = GetScene();

    // Cannot solve when paused if there's no AnimatedModel because it will disturb original pose.
    if (solveWhenPaused_ && !node_->HasComponent<AnimatedModel>())
        solveWhenPaused_ = false;

    if (scene->IsUpdateEnabled() || solveWhenPaused_)
        Solve(timeStep);
}

void IKSolver::UpdateWorldOrigin(const IntVector3& oldOrigin, const IntVector3& newOrigin, const IntVector3& delta)
{
    for (auto& [_, ikNode] : solverNodes_)
        ikNode.previousPosition_ -= delta.ToVector3();
    for (IKSolverComponent* solver : solvers_)
        solver->UpdateWorldOrigin(oldOrigin, newOrigin, delta);
}

void IKSolver::Solve(float timeStep)
{
    if (IsChainTreeExpired())
        solversDirty_ = true;

    if (solversDirty_)
    {
        solversDirty_ = false;
        node_->FindComponents(solvers_, ComponentSearchFlag::SelfOrChildrenRecursiveDerived);
        RebuildSolvers();
    }

    if (solvers_.empty() || solverNodes_.empty())
        return;

    SendIKEvent(true);

    if (solveFromOriginal_)
        UpdateOriginalTransforms();
    else
        SetOriginalTransforms();

    ValidateSettings();
    for (IKSolverComponent* solver : solvers_)
    {
        URHO3D_ASSERT(solver);
        solver->Solve(settings_, timeStep);
    }
    SendIKEvent(false);

    if (auto animatedModel = node_->GetComponent<AnimatedModel>())
        animatedModel->UpdateBoneBoundingBox();
}

void IKSolver::SendIKEvent(bool preSolve)
{
    using namespace IKPreSolve;
    node_->SendEvent(preSolve ? E_IKPRESOLVE : E_IKPOSTSOLVE, //
        ea::forward_as_tuple(P_NODE, node_), //
        ea::forward_as_tuple(P_IKSOLVER, this));
}

bool IKSolver::IsChainTreeExpired() const
{
    if (!solvers_.empty() && solverNodes_.empty())
        return true;

    return ea::any_of(
        solverNodes_.begin(), solverNodes_.end(), [](const IKNodeCache::value_type& entry) { return !entry.first; });
}

void IKSolver::ValidateSettings()
{
    settings_.weight_ = Clamp(settings_.weight_, 0.0f, 1.0f);
    settings_.weightArm_ = Clamp(settings_.weightArm_, 0.0f, 1.0f);
    settings_.weightLeg_ = Clamp(settings_.weightLeg_, 0.0f, 1.0f);
    settings_.weightLimb_ = Clamp(settings_.weightLimb_, 0.0f, 1.0f);
    settings_.weightSpine_ = Clamp(settings_.weightSpine_, 0.0f, 1.0f);
    settings_.weightHead_ = Clamp(settings_.weightHead_, 0.0f, 1.0f);
    settings_.weightChain_ = Clamp(settings_.weightChain_, 0.0f, 1.0f);
    settings_.weightIdentity_ = Clamp(settings_.weightIdentity_, 0.0f, 1.0f);
    settings_.weightRotateTo_ = Clamp(settings_.weightRotateTo_, 0.0f, 1.0f);
}

void IKSolver::RebuildSolvers()
{
    solverNodes_.clear();
    if (solvers_.empty())
        return;

    IKNodeCache solverNodes;
    for (IKSolverComponent* solver : solvers_)
    {
        if (!solver->Initialize(solverNodes))
            return;
    }

    solverNodes_ = ea::move(solverNodes);

    // Reset skeleton on initialization to get true initial pose.
    auto animationController = node_->GetComponent<AnimationController>();
    if (animationController && animationController->IsSkeletonReset())
    {
        if (auto animatedModel = GetComponent<AnimatedModel>())
            animatedModel->GetSkeleton().Reset();
    }

    SetOriginalTransforms();

    for (IKSolverComponent* solver : solvers_)
        solver->NotifyPositionsReady();
}

void IKSolver::SetOriginalTransforms()
{
    const Matrix3x4 worldTransform = node_->GetWorldTransform();
    for (auto& [node, solverNode] : solverNodes_)
    {
        const Matrix3x4 localTransform = IKSolverComponent::GetParentTransform(node, node_);
        solverNode.SetOriginalTransform(localTransform.Translation(), localTransform.Rotation(), worldTransform);
    }
}

void IKSolver::UpdateOriginalTransforms()
{
    const Matrix3x4 worldTransform = node_->GetWorldTransform();
    for (auto& [_, solverNode] : solverNodes_)
        solverNode.UpdateOriginalTransform(worldTransform);
}

const IKNode* IKSolver::GetNodeData(Node* node) const
{
    const auto iter = solverNodes_.find_as(node);
    return iter != solverNodes_.end() ? &iter->second : nullptr;
}

} // namespace Urho3D
