// Copyright (c) 2008-2022 the Urho3D project.
// Copyright (c) 2022-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

/// \file
/// Common interface of the 3D physics implementations: the builtin physics or a plugin.
/// The engine code that does not depend on a physics implementation uses this interface.
/// The engine installs this header, PhysicsDefs.h and PhysicsEvents.h also when the builtin physics is disabled.

#pragma once

#include "Urho3D/Math/BoundingBox.h"
#include "Urho3D/Math/Matrix3x4.h"
#include "Urho3D/Math/Vector3.h"
#include "Urho3D/Physics/PhysicsDefs.h"
#include "Urho3D/Replica/NetworkId.h"
#include "Urho3D/Scene/Component.h"

#include <EASTL/optional.h>

namespace Urho3D
{

class Ray;
class RigidBody;

/// Physics raycast hit.
struct URHO3D_API PhysicsRaycastResult
{
    /// Test for inequality, added to prevent GCC from complaining.
    bool operator !=(const PhysicsRaycastResult& rhs) const
    {
        return position_ != rhs.position_ || normal_ != rhs.normal_ || distance_ != rhs.distance_ || body_ != rhs.body_;
    }

    /// Hit worldspace position.
    Vector3 position_;
    /// Hit worldspace normal.
    Vector3 normal_;
    /// Hit distance from ray origin.
    float distance_{};
    /// Hit fraction.
    float hitFraction_{};
    /// Rigid body that was hit. The physics implementation defines the RigidBody class.
    RigidBody* body_{};
};

/// Physics geometry component for the navigation mesh.
struct NavigationGeometryDesc
{
    /// Physics component that has the geometry.
    Component* component_{};
    /// Transform of the geometry in world space.
    Matrix3x4 worldTransform_;
    /// Bounding box in world space.
    BoundingBox worldBoundingBox_;
};

/// Common interface of the 3D physics world component.
/// Find it with Node::GetDerivedComponent<PhysicsWorldBase>().
class URHO3D_API PhysicsWorldBase : public Component
{
    URHO3D_OBJECT(PhysicsWorldBase, Component);

public:
    using Component::Component;

    /// Queries.
    /// @{
    /// Perform a physics world raycast and return all hits.
    virtual void Raycast(ea::vector<PhysicsRaycastResult>& result, const Ray& ray, float maxDistance,
        unsigned collisionMask = M_MAX_UNSIGNED) = 0;
    /// Perform a physics world raycast and return the closest hit.
    virtual void RaycastSingle(
        PhysicsRaycastResult& result, const Ray& ray, float maxDistance, unsigned collisionMask = M_MAX_UNSIGNED) = 0;
    /// Perform a physics world segmented raycast and return the closest hit. Useful for big scenes with many bodies.
    /// overlapDistance is used to make sure there are no gap between segments, and must be smaller than segmentDistance.
    virtual void RaycastSingleSegmented(PhysicsRaycastResult& result, const Ray& ray, float maxDistance,
        float segmentDistance, unsigned collisionMask = M_MAX_UNSIGNED, float overlapDistance = 0.1f) = 0;
    /// Perform a physics world swept sphere test and return the closest hit.
    virtual void SphereCast(PhysicsRaycastResult& result, const Ray& ray, float radius, float maxDistance,
        unsigned collisionMask = M_MAX_UNSIGNED) = 0;
    /// @}

    /// Simulation.
    /// @{
    /// Set gravity.
    virtual void SetGravity(const Vector3& gravity) = 0;
    /// Return gravity.
    virtual Vector3 GetGravity() const = 0;
    /// Set simulation steps per second.
    virtual void SetFps(int fps) = 0;
    /// Return simulation steps per second.
    virtual int GetFps() const = 0;
    /// Set whether to interpolate between simulation steps.
    virtual void SetInterpolation(bool enable) = 0;
    /// Return whether interpolation between simulation steps is enabled.
    virtual bool GetInterpolation() const = 0;
    /// Set whether the physical world is updated manually by external code.
    virtual void SetManualUpdate(bool enabled) = 0;
    /// Custom simulation with explicit steps and extrapolation/interpolation time.
    virtual void CustomUpdate(
        unsigned numSteps, float fixedTimeStep, float overtime, ea::optional<NetworkFrameSync> sync) = 0;
    /// @}

    /// Navigation mesh geometry.
    /// @{
    /// Append the compatible physics geometry of the node.
    /// If the node has no compatible geometry, the navigation mesh uses the drawables.
    virtual void CollectNavigationGeometry(Node* node, ea::vector<NavigationGeometryDesc>& result) const {}
    /// Append the triangles of a component from CollectNavigationGeometry.
    /// The transform applies to the geometry in the space of the component.
    /// Return false if the component is not a physics geometry component.
    virtual bool BuildNavigationGeometry(Component* component, const Matrix3x4& transform,
        ea::vector<Vector3>& vertices, ea::vector<int>& indices) const { return false; }
    /// @}
};

} // namespace Urho3D
