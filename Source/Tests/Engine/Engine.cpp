// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#include "../CommonUtils.h"

#include <Urho3D/Engine/Engine.h>
#include <Urho3D/Engine/EngineDefs.h>
#include <Urho3D/IO/FileSystem.h>
#include <Urho3D/Math/RandomEngine.h>
#include <Urho3D/Plugins/PluginManager.h>

TEST_CASE("Engine started multiple times in same process")
{
    {
        auto context = Tests::GetOrCreateContext(Tests::CreateCompleteContext);
    }

    {
        auto context = Tests::GetOrCreateContext(Tests::CreateCompleteContext);
    }
}

TEST_CASE("Random engine is stable for given seed")
{
    RandomEngine re(12);
    REQUIRE(re.GetUInt() == 579251);
    REQUIRE(re.GetUInt() == 43785880);
    REQUIRE(re.GetUInt() == 464353102);
};

TEST_CASE("Plugin directories are the program directory and then EP_PLUGIN_PATHS")
{
    auto context = Tests::GetOrCreateContext(Tests::CreateCompleteContext);
    auto engine = context->GetSubsystem<Engine>();
    const ea::string programDir = context->GetSubsystem<FileSystem>()->GetProgramDir();

    engine->SetParameter(EP_PLUGIN_PATHS, "/tmp/a;rel;;/tmp/a/");
    const auto pluginManager = MakeShared<PluginManager>(context);
    engine->SetParameter(EP_PLUGIN_PATHS, EMPTY_STRING);

    const StringVector expected{programDir, "/tmp/a/", programDir + "rel/"};
    REQUIRE(pluginManager->GetBinaryDirectories() == expected);
}

// Dynamic plugins are not supported in static builds.
#if URHO3D_PLUGINS && !URHO3D_STATIC
namespace
{

class FakePlugin : public Plugin
{
public:
    FakePlugin(Context* context, const ea::string& name, bool reloadSupported)
        : Plugin(context)
        , reloadSupported_(reloadSupported)
    {
        SetPluginName(name);
    }

    bool IsReloadSupported() const override { return reloadSupported_; }

private:
    const bool reloadSupported_;
};

class FakePluginInstance : public PluginInstance
{
public:
    FakePluginInstance(Context* context, const ea::string& name, bool reloadSupported)
        : PluginInstance(context)
        , reloadSupported_(reloadSupported)
    {
        SetName(name);
    }

    bool Load() override
    {
        plugin_ = MakeShared<FakePlugin>(context_, GetName(), reloadSupported_);
        return true;
    }

    bool PerformUnload() override
    {
        if (!plugin_)
            return false;

        plugin_->Dispose();
        plugin_ = nullptr;
        return true;
    }

private:
    const bool reloadSupported_;
};

} // namespace

TEST_CASE("Plugin without reload support stays loaded when other plugins reload")
{
    auto context = Tests::GetOrCreateContext(Tests::CreateCompleteContext);

    {
        const auto pluginManager = MakeShared<PluginManager>(context);

        const auto reloadablePlugin = MakeShared<FakePluginInstance>(context, "Test.Reloadable", true);
        const auto nonReloadablePlugin = MakeShared<FakePluginInstance>(context, "Test.NonReloadableDynamic", false);

        pluginManager->AddDynamicPlugin(reloadablePlugin);
        pluginManager->AddDynamicPlugin(nonReloadablePlugin);

        pluginManager->SetPluginsLoaded({"Test.Reloadable", "Test.NonReloadableDynamic"});
        pluginManager->Commit();

        const WeakPtr<Plugin> oldDynamicReloadablePlugin{reloadablePlugin->GetPlugin()};
        const WeakPtr<Plugin> oldDynamicNonReloadablePlugin{nonReloadablePlugin->GetPlugin()};

        // Non-reloadable plugin stays loaded even after reload
        pluginManager->Reload();
        pluginManager->Commit();

        REQUIRE(reloadablePlugin->GetPlugin() != oldDynamicReloadablePlugin);
        REQUIRE(nonReloadablePlugin->GetPlugin() == oldDynamicNonReloadablePlugin);

        // Non-reloadable plugin stays loaded after it is removed from the list.
        pluginManager->SetPluginsLoaded({});
        pluginManager->Commit();

        REQUIRE(reloadablePlugin->GetPlugin() == nullptr);
        REQUIRE(nonReloadablePlugin->GetPlugin() == oldDynamicNonReloadablePlugin);
    }
}
#endif
