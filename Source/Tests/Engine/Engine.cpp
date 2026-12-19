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

struct PluginCounters
{
    int numLoads_{};
    int numUnloads_{};
};

class CountingPlugin : public Plugin
{
public:
    CountingPlugin(Context* context, PluginCounters& counters, bool reloadSupported)
        : Plugin(context)
        , counters_(counters)
        , reloadSupported_(reloadSupported)
    {
    }

    bool IsReloadSupported() const override { return reloadSupported_; }

protected:
    void Load() override { ++counters_.numLoads_; }
    void Unload() override { ++counters_.numUnloads_; }

private:
    PluginCounters& counters_;
    const bool reloadSupported_;
};

/// Plugin instance without a library. It creates a new plugin object on each load, as a library does.
class FakePluginInstance : public PluginInstance
{
public:
    FakePluginInstance(Context* context, const ea::string& name, PluginCounters& counters, bool reloadSupported)
        : PluginInstance(context)
        , counters_(counters)
        , reloadSupported_(reloadSupported)
    {
        SetName(name);
    }

    bool Load() override
    {
        plugin_ = MakeShared<CountingPlugin>(context_, counters_, reloadSupported_);
        plugin_->SetPluginName(name_);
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
    PluginCounters& counters_;
    const bool reloadSupported_;
};

} // namespace

TEST_CASE("Plugin without reload support stays loaded when other plugins reload")
{
    auto context = Tests::GetOrCreateContext(Tests::CreateCompleteContext);

    PluginCounters reloadable;
    PluginCounters kept;
    PluginCounters keptStatic;
    {
        const auto pluginManager = MakeShared<PluginManager>(context);
        pluginManager->AddDynamicPlugin(new FakePluginInstance(context, "Test.Reloadable", reloadable, true));
        const auto keptInstance = MakeShared<FakePluginInstance>(context, "Test.Kept", kept, false);
        pluginManager->AddDynamicPlugin(keptInstance);
        const auto staticPlugin = MakeShared<CountingPlugin>(context, keptStatic, false);
        staticPlugin->SetPluginName("Test.KeptStatic");
        pluginManager->AddStaticPlugin(staticPlugin);

        pluginManager->SetPluginsLoaded({"Test.Reloadable", "Test.Kept", "Test.KeptStatic"});
        pluginManager->Commit();
        REQUIRE(reloadable.numLoads_ == 1);
        REQUIRE(kept.numLoads_ == 1);
        REQUIRE(keptStatic.numLoads_ == 1);

        pluginManager->Reload();
        pluginManager->Commit();
        REQUIRE(reloadable.numLoads_ == 2);
        REQUIRE(reloadable.numUnloads_ == 1);
        REQUIRE(kept.numLoads_ == 1);
        REQUIRE(kept.numUnloads_ == 0);
        REQUIRE(keptStatic.numLoads_ == 1);
        REQUIRE(keptStatic.numUnloads_ == 0);

        // A plugin without reload support stays loaded after it is removed from the list.
        pluginManager->SetPluginsLoaded({"Test.Reloadable", "Test.KeptStatic"});
        pluginManager->Commit();
        REQUIRE(kept.numUnloads_ == 0);
        REQUIRE(pluginManager->IsPluginLoaded("Test.Kept"));

        // A plugin without reload support ignores an unload request.
        keptInstance->Unload();
        pluginManager->Commit();
        REQUIRE(kept.numUnloads_ == 0);
        REQUIRE(pluginManager->IsPluginLoaded("Test.Kept"));
    }
    REQUIRE(kept.numUnloads_ == 1);
    REQUIRE(keptStatic.numUnloads_ == 1);
}
#endif
