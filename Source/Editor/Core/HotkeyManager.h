// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#pragma once

#include "../EditorApi.h"

#include <Urho3D/Core/Object.h>
#include <Urho3D/Core/Timer.h>
#include <Urho3D/Container/ConstString.h>
#include <Urho3D/Input/InputConstants.h>

#include <EASTL/shared_ptr.h>
#include <EASTL/map.h>
#include <EASTL/vector.h>
#include <EASTL/unordered_set.h>

namespace Urho3D
{

/// Mouse and keyboard combination that can be used as Editor hotkey.
class EditorHotkey
{
public:
    EditorHotkey() = default;
    explicit EditorHotkey(const ea::string& command) : command_(command) {}

    /// Check hotkey state
    /// @{
    bool IsValid() const;
    bool IsTextInputFriendly() const;

    bool CheckKeyboardQualifiers() const;
    bool CheckMouseQualifiers() const;
    bool CheckKeyboardPress() const;
    bool CheckMousePress() const;
    bool Check() const;
    /// @}

    /// Return hotkey text
    /// @{
    ea::string GetQualifiersString() const;
    ea::string GetPressString() const;
    ea::string GetHoldString() const;
    ea::string ToString() const;
    /// @}

    /// Hotkey builder
    /// @{
    EditorHotkey& Press(Key key) { keyPressed_ = key; return *this; }
    EditorHotkey& Press(Scancode scancode) { scancodePressed_ = scancode; return *this; }
    EditorHotkey& Press(MouseButton button) { mouseButtonPressed_ = button; mouseButtonsUp_.Set(button, false); return *this; }

    EditorHotkey& Hold(Key key) { keyDown_ = key; return *this; }
    EditorHotkey& Hold(Scancode scancode) { scancodeDown_ = scancode; return *this; }
    EditorHotkey& Hold(MouseButton button) { mouseButtonsDown_.Set(button, true); mouseButtonsUp_.Set(button, false); return *this; }

    EditorHotkey& Shift() { qualifiersDown_.Set(QUAL_SHIFT, true); qualifiersUp_.Set(QUAL_SHIFT, false); return *this; }
    EditorHotkey& Ctrl() { qualifiersDown_.Set(QUAL_CTRL, true); qualifiersUp_.Set(QUAL_CTRL, false); return *this; }
    EditorHotkey& Alt() { qualifiersDown_.Set(QUAL_ALT, true); qualifiersUp_.Set(QUAL_ALT, false); return *this; }

    EditorHotkey& MaybeShift() { qualifiersUp_.Set(QUAL_SHIFT, false); return *this; }
    EditorHotkey& MaybeCtrl() { qualifiersUp_.Set(QUAL_CTRL, false); return *this; }
    EditorHotkey& MaybeAlt() { qualifiersUp_.Set(QUAL_ALT, false); return *this; }

    EditorHotkey& MaybeMouse() { mouseButtonsUp_ = MOUSEB_NONE; return *this; }
    /// @}

public:
    ea::string command_;

    QualifierFlags qualifiersDown_{};
    QualifierFlags qualifiersUp_{QUAL_SHIFT | QUAL_CTRL | QUAL_ALT};

    MouseButton mouseButtonPressed_{};
    MouseButtonFlags mouseButtonsDown_{};
    MouseButtonFlags mouseButtonsUp_{MOUSEB_ANY};

    Key keyPressed_{};
    Key keyDown_{};
    Scancode scancodePressed_{};
    Scancode scancodeDown_{};
};

/// Class used to manage and dispatch hotkeys.
class URHO3D_EDITOR_API HotkeyManager : public Object
{
    URHO3D_OBJECT(HotkeyManager, Object);

public:
    using HotkeyCallback = ea::function<void()>;
    template <class T> using HotkeyMemberCallback = void(T::*)();

    struct HotkeyBinding
    {
        HotkeyBinding(Object* owner, const EditorHotkey& hotkey, HotkeyCallback callback);
        explicit HotkeyBinding(const EditorHotkey& hotkey);

        WeakPtr<Object> owner_;
        EditorHotkey hotkey_;
        HotkeyCallback callback_;
        bool isPassive_{};
        bool isTextInputFriendly_{};
    };
    using HotkeyBindingPtr = ea::shared_ptr<HotkeyBinding>;
    using HotkeyBindingMap = ea::map<ea::string, ea::vector<HotkeyBindingPtr>>;

    explicit HotkeyManager(Context* context);

    /// Bind new hotkeys. Hotkeys for expired objects will be automatically removed.
    /// @{
    void BindPassiveHotkey(const EditorHotkey& hotkey);
    void BindHotkey(Object* owner, const EditorHotkey& hotkey, HotkeyCallback callback);
    template <class T> void BindHotkey(T* owner, const EditorHotkey& hotkey, HotkeyMemberCallback<T> callback);
    /// @}

    /// Return currently bound hotkey combination for given hotkey.
    const EditorHotkey& GetHotkey(const ea::string& command) const;
    const EditorHotkey& GetHotkey(const EditorHotkey& hotkey) const;
    ea::string GetHotkeyLabel(const EditorHotkey& hotkey) const;
    bool IsHotkeyActive(const EditorHotkey& hotkey) const;

    const HotkeyBindingMap& GetBindings() const { return hotkeyByCommand_; }

    /// Routine maintenance, no user logic is performed
    /// @{
    void RemoveExpired();
    void Update();
    /// @}

    /// Check and invoke all hotkeys corresponding to the owner.
    void InvokeFor(Object* owner);

private:
    static bool IsBindingExpired(const HotkeyBindingPtr& ptr);
    HotkeyBindingPtr FindByCommand(const ea::string& command) const;

    unsigned cleanupMs_{1000};
    Timer cleanupTimer_;

    ea::unordered_map<WeakPtr<Object>, ea::vector<HotkeyBindingPtr>> hotkeyByOwner_;
    HotkeyBindingMap hotkeyByCommand_;

    ea::unordered_set<ea::string> invokedCommands_;
    bool isTextInputConsumed_{};
};


template <class T>
void HotkeyManager::BindHotkey(T* owner, const EditorHotkey& hotkey, HotkeyMemberCallback<T> callback)
{
    BindHotkey(owner, hotkey, [owner, callback]() { (owner->*callback)(); });
}

}
