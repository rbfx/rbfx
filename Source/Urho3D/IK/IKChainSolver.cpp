// Copyright (c) 2022-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#include "Urho3D/Precompiled.h"

#include "Urho3D/IK/IKChainSolver.h"

#include "Urho3D/Core/Context.h"
#include "Urho3D/Graphics/DebugRenderer.h"
#include "Urho3D/IK/IKSolver.h"
#include "Urho3D/IO/Log.h"
#include "Urho3D/Math/Sphere.h"
#include "Urho3D/Scene/Node.h"

namespace Urho3D
{

IKChainSolver::IKChainSolver(Context* context)
    : IKSolverComponent(context)
{
}

IKChainSolver::~IKChainSolver()
{
}

void IKChainSolver::RegisterObject(Context* context)
{
    context->AddFactoryReflection<IKChainSolver>(Category_IK);

    URHO3D_ATTRIBUTE_EX("Bone Names", StringVector, boneNames_, OnTreeDirty, Variant::emptyStringVector, AM_DEFAULT);
    URHO3D_ATTRIBUTE_EX("Target Name", ea::string, targetName_, OnTreeDirty, EMPTY_STRING, AM_DEFAULT);
}

void IKChainSolver::DrawDebugGeometry(DebugRenderer* debug, bool depthTest)
{
    const auto& segments = chain_.GetSegments();
    for (const IKNodeSegment& segment : segments)
    {
        const bool isLastSegment = &segment == &segments.back();
        DrawIKNode(debug, *segment.beginNode_, isLastSegment);
        DrawIKSegment(debug, *segment.beginNode_, *segment.endNode_);
        if (isLastSegment)
            DrawIKNode(debug, *segment.endNode_, false);
    }

    if (target_)
        DrawIKTarget(debug, target_, false);
}

bool IKChainSolver::InitializeNodes(IKNodeCache& nodeCache)
{
    target_ = AddCheckedNode(nodeCache, targetName_);
    if (!target_)
        return false;

    if (boneNames_.size() < 2)
        return false;

    IKFabrikChain chain;
    for (const ea::string& boneName : boneNames_)
    {
        IKNode* bone = AddSolverNode(nodeCache, boneName);
        if (!bone)
            return false;

        chain.AddNode(bone);
    }

    chain_ = ea::move(chain);
    localPositions_.resize(chain_.GetSegments().size());
    return true;
}

void IKChainSolver::UpdateChainLengths(const Transform& inverseLocalFrameOfReference)
{
    chain_.UpdateLengths();
}

void IKChainSolver::SolveInternal(const Transform& frameOfReference, const IKSolverSettings& settings, float timeStep)
{
    const float weight = Clamp(settings.weight_ * settings.weightChain_, 0.0f, 1.0f);

    if (weight < M_LARGE_EPSILON)
        return;

    chain_.Solve(target_->GetWorldPosition(), settings);

    if (weight != 1.0f)
    {
        const auto& segments = chain_.GetSegments();
        const unsigned numSegments = segments.size();

        for (unsigned i = 0; i < numSegments; ++i)
        {
            const IKNode& beginNode = *segments[i].beginNode_;
            const IKNode& endNode = *segments[i].endNode_;
            localPositions_[i] = beginNode.rotation_.Inverse() * (endNode.position_ - beginNode.position_);
        }

        for (IKNode* boneNode : chain_.GetNodes())
        {
            const Quaternion originalRotation = boneNode->previousRotation_;
            const Quaternion targetRotation = boneNode->rotation_;
            boneNode->rotation_ = originalRotation.Slerp(targetRotation, weight);
        }

        for (unsigned i = 0; i < numSegments; ++i)
        {
            const IKNode& beginNode = *segments[i].beginNode_;
            IKNode& endNode = *segments[i].endNode_;
            endNode.position_ = beginNode.position_ + beginNode.rotation_ * localPositions_[i];
        }
    }
}

} // namespace Urho3D
