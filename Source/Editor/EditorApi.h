// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#pragma once

#include <Urho3D/Urho3D.h>

/// Export macro of EditorLibrary. It follows the pattern of URHO3D_API.
/// A shared EditorLibrary exports only the annotated classes and functions on Windows.
/// An editor plugin gets a link error for a type without this macro. Then add the macro to that type.
#ifdef URHO3D_STATIC
#   define URHO3D_EDITOR_API
#elif defined(URHO3D_EDITOR_EXPORTS)
#   define URHO3D_EDITOR_API URHO3D_EXPORT_API
#else
#   define URHO3D_EDITOR_API URHO3D_IMPORT_API
#endif
