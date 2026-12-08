// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#include "../Project/ToolManager.h"

#include <Urho3D/Core/CoreEvents.h>
#include <Urho3D/IO/ArchiveSerialization.h>
#include <Urho3D/IO/FileSystem.h>
#include <Urho3D/SystemUI/SystemUI.h>
#include <Urho3D/SystemUI/Widgets.h>

#include <IconFontCppHeaders/IconsFontAwesome6.h>

namespace Urho3D
{

namespace
{

static const ea::string blenderDownloadUrl = "https://www.blender.org/download/";

}

ToolManager::ToolManager(Context* context)
    : SettingsPage(context)
{
    SubscribeToEvent(E_UPDATE, &ToolManager::Update);
}

ToolManager::~ToolManager()
{
}

ea::string ToolManager::GetBlender() const
{
    return blender_.path_.empty() ? "blender" : blender_.path_;
}

void ToolManager::SerializeInBlock(Archive& archive)
{
    if (!archive.IsInput())
    {
        if (blender_.firstScan_)
            ScanBlender(true);
    }

    SerializeOptionalValue(archive, "BlenderFound", blender_.found_);
    SerializeOptionalValue(archive, "BlenderPath", blender_.path_);

    if (archive.IsInput())
    {
        blender_.firstScan_ = false;
    }
}

void ToolManager::RenderSettings()
{
    ui::Text("Path to Blender executable (use system PATH if empty):");
    RenderStatus(blender_.found_, blender_.path_, blenderDownloadUrl);
    if (ui::InputText("##BlenderPath", &blender_.path_))
        ScanBlender();

    ui::Separator();

    if (ui::Button(ICON_FA_ARROWS_ROTATE " Refresh All"))
    {
        ScanBlender();
    }
}

void ToolManager::RenderStatus(bool found, const ea::string& path, const ea::string& hint)
{
    if (found)
    {
        const ColorScopeGuard guard{ImGuiCol_Text, ImVec4{0.0f, 1.0f, 0.0f, 1.0f}};
        ui::Text(ICON_FA_SQUARE_CHECK " Tool is found and available");
    }
    else
    {
        {
            const ColorScopeGuard guard{ImGuiCol_Text, ImVec4{1.0f, 0.0f, 0.0f, 1.0f}};
            if (!path.empty())
                ui::Text(ICON_FA_TRIANGLE_EXCLAMATION " Tool is not found by the path '%s'", path.c_str());
            else
                ui::Text(ICON_FA_TRIANGLE_EXCLAMATION " Tool is not found in system PATH");
        }

        Widgets::TextURL("Download 3rdParty tool...", hint);
    }
}

void ToolManager::Update()
{
    if (blender_.scanPending_ || blender_.firstScan_)
        ScanBlender(blender_.firstScan_);
}

void ToolManager::ScanBlender(bool force)
{
    blender_.scanPending_ = true;
    if (!force && blender_.scanTimer_.GetMSec(false) < scanCooldownMs_)
        return;

    ea::string dummy;
    auto fs = GetSubsystem<FileSystem>();
    blender_.found_ = fs->SystemRun(GetBlender(), {"-b", "-noaudio", "--python-expr", "import bpy; bpy.ops.wm.quit_blender()"}, dummy) >= 0;

    blender_.scanTimer_.Reset();
    blender_.scanPending_ = false;
    blender_.firstScan_ = false;
}

}
