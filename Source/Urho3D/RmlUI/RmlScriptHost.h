// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#pragma once

#include "Urho3D/Core/Variant.h"

#include <EASTL/string.h>
#include <EASTL/vector.h>

namespace Rml
{
class ElementDocument;
class Event;
} // namespace Rml

namespace Urho3D
{

class RmlUIComponent;

/// Kind of one argument of a script call.
enum class RmlScriptArgKind
{
    Value,
    Event,
    This,
    Target,
    Document,
    ElementId
};

/// Parsed script call from a markup attribute.
struct RmlScriptCall
{
    /// Function name.
    ea::string function_;
    /// Argument values: int, int64, double, bool or string.
    ea::vector<Variant> args_;
    /// Argument kinds. For ElementId, args_[i] holds the id string.
    ea::vector<RmlScriptArgKind> kinds_;
    /// Attribute text, for error reports.
    ea::string source_;
};

/// Interface of a script system that handles script tags of RmlUI documents.
/// Set it with RmlUI::SetScriptHost. The host is global because the RmlUi factory is global.
/// Call SetScriptHost on the main thread before the first RmlUI exists.
/// Every callback that has an owner argument accepts a null owner.
class URHO3D_API RmlScriptHost
{
public:
    virtual ~RmlScriptHost() = default;
    /// Called for each script tag of a document, during the parse.
    /// The owner is null when the document has no component.
    virtual void OnDocumentScript(
        Rml::ElementDocument* document, RmlUIComponent* owner, const ea::string& sourcePath, bool isInline) = 0;
    /// Called after the document is parsed.
    /// The owner is null when the document has no component, for example a debugger document.
    virtual void OnDocumentLoaded(Rml::ElementDocument* document, RmlUIComponent* owner) = 0;
    /// Called before the document is destroyed.
    virtual void OnDocumentUnload(Rml::ElementDocument* document) = 0;
    /// Called for a parsed script call of an event listener.
    virtual void ProcessScriptCall(const RmlScriptCall& call, Rml::Event& event) = 0;
};

} // namespace Urho3D
