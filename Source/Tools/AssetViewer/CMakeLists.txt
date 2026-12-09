# Copyright (c) 2026 the rbfx project.
# This work is licensed under the terms of the MIT license.

return_if_not_tool(AssetViewer)

if (NOT URHO3D_SYSTEMUI)
    return ()
endif ()

file (GLOB SOURCE_FILES *.cpp *.h)
if (NOT URHO3D_WIN32_CONSOLE)
    set (PLATFORM WIN32)
endif ()

add_executable (AssetViewer ${PLATFORM} ${SOURCE_FILES})
# tinygltf is private to the Urho3D library, so link it directly.
target_link_libraries (AssetViewer Urho3D tinygltf)
install_tools(AssetViewer)

install_target_runtime_deps(TARGET AssetViewer COMPONENT Tools)
