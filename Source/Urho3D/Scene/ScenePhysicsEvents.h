// Copyright (c) 2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

/// \file
/// Events for a physics implementation in a plugin. The engine sends them on the Scene
/// only if the builtin physics is disabled.

#pragma once

#include "Urho3D/Core/Object.h"

namespace Urho3D
{

/// One particle wants to move and bounce. A handler updates the position and the velocity.
URHO3D_EVENT(E_PARTICLEBOUNCE, ParticleBounce)
{
    URHO3D_PARAM(P_NODE, Node);                 // Node pointer
    URHO3D_PARAM(P_POSITION, Position);         // Vector3, local, in and out
    URHO3D_PARAM(P_VELOCITY, Velocity);         // Vector3, in and out
    URHO3D_PARAM(P_TIMESTEP, TimeStep);         // float
    URHO3D_PARAM(P_BOUNCEFACTOR, BounceFactor); // float
    URHO3D_PARAM(P_DAMPEN, Dampen);             // float
    URHO3D_PARAM(P_HANDLED, Handled);           // bool, out
}

/// The navigation mesh collects the physics geometry of a node.
URHO3D_EVENT(E_NAVIGATIONGEOMETRYCOLLECT, NavigationGeometryCollect)
{
    URHO3D_PARAM(P_NODE, Node);                                 // Node pointer
    URHO3D_PARAM(P_GEOMETRYLIST, GeometryList);                 // NavigationGeometryInfoVector pointer
    URHO3D_PARAM(P_INVERSEROOTTRANSFORM, InverseRootTransform); // Matrix3x4
    URHO3D_PARAM(P_AREAID, AreaID);                             // unsigned
    URHO3D_PARAM(P_HANDLED, Handled);                           // bool, out
}

/// The navigation mesh builds a tile from a component that is not a Drawable.
/// A handler appends triangles to the build data or returns a model.
URHO3D_EVENT(E_NAVIGATIONGEOMETRYBUILD, NavigationGeometryBuild)
{
    URHO3D_PARAM(P_COMPONENT, Component); // Component pointer
    URHO3D_PARAM(P_BUILDDATA, BuildData); // NavBuildData pointer
    URHO3D_PARAM(P_TRANSFORM, Transform); // Matrix3x4
    URHO3D_PARAM(P_AREAID, AreaID);       // unsigned
    URHO3D_PARAM(P_MODEL, Model);         // Model pointer, out
    URHO3D_PARAM(P_LODLEVEL, LodLevel);   // unsigned, out
}

/// A network synchronizer starts or stops the manual update of the physics.
URHO3D_EVENT(E_PHYSICSSYNCSETUP, PhysicsSyncSetup)
{
    URHO3D_PARAM(P_ENABLE, Enable); // bool
    URHO3D_PARAM(P_SERVER, Server); // bool, only if enabled
}

/// The network synchronizer asks for the physics frequency.
URHO3D_EVENT(E_PHYSICSSYNCFREQUENCY, PhysicsSyncFrequency)
{
    URHO3D_PARAM(P_FPS, Fps); // unsigned, out
}

/// The network synchronizer steps the physics.
URHO3D_EVENT(E_PHYSICSSYNCUPDATE, PhysicsSyncUpdate)
{
    URHO3D_PARAM(P_NUMSTEPS, NumSteps);               // unsigned
    URHO3D_PARAM(P_TIMESTEP, TimeStep);               // float
    URHO3D_PARAM(P_ACCUMULATEDTIME, AccumulatedTime); // float
    URHO3D_PARAM(P_SYNC, Sync);                       // ea::optional<NetworkFrameSync> pointer
}

} // namespace Urho3D
