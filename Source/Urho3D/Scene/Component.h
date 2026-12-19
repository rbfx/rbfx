// Copyright (c) 2008-2022 the Urho3D project.
// Copyright (c) 2022-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#pragma once

#include "Urho3D/Scene/Serializable.h"

namespace Urho3D
{

class DebugRenderer;
class Node;
class Scene;

/// Autoremove is used by some components for automatic removal from the scene hierarchy upon completion of an action, for example sound or particle effect.
enum AutoRemoveMode
{
    REMOVE_DISABLED = 0,
    REMOVE_COMPONENT,
    REMOVE_NODE
};

/// Base class for components. Components can be created to scene nodes.
/// @templateversion
class URHO3D_API Component : public Serializable
{
    URHO3D_OBJECT(Component, Serializable);

    friend class Node;
    friend class Scene;

public:
    /// Construct.
    explicit Component(Context* context);
    /// Destruct.
    ~Component() override;

    /// Handle enabled/disabled state change.
    virtual void OnSetEnabled() { }

    /// Evaluate effective attribute scope.
    /// It is a hint for the Editor to know what is affected by the component addition/removal
    /// so it can generate optimal undo/redo actions.
    AttributeScopeHint GetEffectiveScopeHint() const;

    /// Save as binary data. Return true if successful.
    bool Save(Serializer& dest) const override;
    /// Save as XML data. Return true if successful.
    bool SaveXML(XMLElement& dest) const override;
    /// Save as JSON data. Return true if successful.
    bool SaveJSON(JSONValue& dest) const override;
    /// Return the depended on nodes to order network updates.
    virtual void GetDependencyNodes(ea::vector<Node*>& dest);
    /// Visualize the component as debug geometry.
    virtual void DrawDebugGeometry(DebugRenderer* debug, bool depthTest);

    /// Return whether the component provides auxiliary data.
    /// Only components directly attached to the Scene can have auxiliary data.
    /// Auxiliary data is not supported in prefabs.
    virtual bool HasAuxiliaryData() const { return false; }
    /// Serialize auxiliary data from/to the current block of the archive. May throw ArchiveException.
    virtual void SerializeAuxiliaryData(Archive& archive) {}

    /// Set enabled/disabled state.
    /// @property
    void SetEnabled(bool enable);
    /// Remove from the scene node. If no other shared pointer references exist, causes immediate deletion.
    void Remove();

    /// Return ID.
    /// @property{get_id}
    unsigned GetID() const { return id_; }

    /// Return scene node.
    /// @property
    Node* GetNode() const { return node_; }

    /// Return the scene the node belongs to.
    Scene* GetScene() const;

    /// Return whether is enabled.
    /// @property
    bool IsEnabled() const { return enabled_; }
    /// Return whether is effectively enabled (node is also enabled).
    /// @property
    bool IsEnabledEffective() const;

    /// Return full component name for debugging. Unique for each component in the scene. Slow!
    ea::string GetFullNameDebug() const;

    /// Return component in the same scene node by type. If there are several, returns the first.
    Component* GetComponent(StringHash type) const;
    /// Template version of returning a component in the same scene node by type.
    template <class T> T* GetComponent() const;
    /// Return index of this component in the node.
    unsigned GetIndexInParent() const;

protected:
    /// Handle scene node being assigned at creation.
    virtual void OnNodeSet(Node* previousNode, Node* currentNode);
    /// Handle scene being assigned. This may happen several times during the component's lifetime. Scene-wide subsystems and events are subscribed to here.
    virtual void OnSceneSet(Scene* previousScene, Scene* scene);
    /// Handle scene node transform dirtied.
    virtual void OnMarkedDirty(Node* node);
    /// Handle scene node enabled status changing.
    virtual void OnNodeSetEnabled(Node* node);
    /// Set ID. Called by Scene.
    /// @property{set_id}
    void SetID(unsigned id);
    /// Set scene node. Called by Node when creating the component.
    void SetNode(Node* node);
    /// Return the scene. It sends out fixed update events on behalf of the physics worlds.
    /// @deprecated Subscribe to the fixed update events of the scene.
    URHO3D_DEPRECATED Scene* GetFixedUpdateSource() { return GetScene(); }
    /// Perform autoremove. Called by subclasses. Caller should keep a weak pointer to itself to check whether was actually removed, and return immediately without further member operations in that case.
    void DoAutoRemove(AutoRemoveMode mode);

    /// Scene node.
    Node* node_;
    /// Unique ID within the scene.
    unsigned id_;
    /// Network update queued flag.
    bool networkUpdate_;
    /// Enabled flag.
    bool enabled_;
};

template <class T> T* Component::GetComponent() const { return static_cast<T*>(GetComponent(T::GetTypeStatic())); }

}
