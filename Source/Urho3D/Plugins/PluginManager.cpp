// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#include "Urho3D/Precompiled.h"

#include "Urho3D/Plugins/PluginManager.h"

#include "Urho3D/Core/CoreEvents.h"
#include "Urho3D/Core/ProcessUtils.h"
#include "Urho3D/Engine/Engine.h"
#include "Urho3D/Engine/EngineDefs.h"
#include "Urho3D/Engine/EngineEvents.h"
#include "Urho3D/IO/ArchiveSerialization.h"
#include "Urho3D/IO/BinaryArchive.h"
#include "Urho3D/IO/FileSystem.h"
#include "Urho3D/IO/Log.h"
#include "Urho3D/IO/MemoryBuffer.h"
#include "Urho3D/Plugins/DynamicLibraryPluginInstance.h"
#include "Urho3D/Plugins/ScriptBundlePluginInstance.h"

#include <EASTL/bonus/adaptors.h>
#include <EASTL/finally.h>

namespace Urho3D
{

namespace
{

auto& GetRegistry()
{
    static ea::unordered_map<ea::string, PluginFactory> registry;
    return registry;
}

ea::string PathToName(const ea::string& path)
{
#if !_WIN32
    if (path.ends_with(DYN_LIB_SUFFIX))
    {
        ea::string name = GetFileName(path);
#if __linux__ || __APPLE__ || __EMSCRIPTEN__
        if (name.starts_with("lib"))
            name = name.substr(3);
#endif
        return name;
    }
#endif
    if (path.ends_with(".dll"))
        return GetFileName(path);

    return EMPTY_STRING;
}

void RemoveUnwantedBinaries(StringVector& binaries)
{
    static const ea::unordered_set<ea::string> ignoredBinaries{
        "Urho3D",
    };

    ea::erase_if(binaries, [](const ea::string& fileName) { return ignoredBinaries.contains(PathToName(fileName)); });
}

bool IsReloadingEnabled(Context* context)
{
    const auto engine = context->GetSubsystem<Engine>();
    return !engine->IsHeadless() && engine->GetParameter(EP_RELOAD_PLUGINS).GetBool();
}

/// Don't touch anything related to hot-reloading during application lifetime:
/// Clear directory once and create unique folders for each reload.
/// @{
static bool clearTemporaryDirectories = true;
static unsigned temporaryDirectoryRevision = 0;
/// @}

/// Return the program directory, then the directories in EP_PLUGIN_PATHS.
/// Relative paths are relative to the program directory, the same as EP_RESOURCE_PREFIX_PATHS.
StringVector GetPluginDirectories(Context* context, const ea::string& programDir)
{
    StringVector result{programDir};
    if (auto engine = context->GetSubsystem<Engine>())
    {
        const StringVector paths = engine->GetParameter(EP_PLUGIN_PATHS).GetString().split(';');
        for (const ea::string& dir : GetAbsolutePaths(paths, programDir, true))
        {
            if (!result.contains(dir))
                result.push_back(dir);
        }
    }
    return result;
}

/// Return whether the plugin stays loaded during hot-reload. All plugins unload when PluginManager is destroyed.
bool IsKeptOnReload(const PluginInstance& plugin)
{
    const Plugin* application = plugin.GetPlugin();
    return application && !application->IsReloadSupported() && !plugin.IsUnloading();
}

} // namespace

PluginStack::PluginStack(PluginManager* manager, const StringVector& plugins, const StringVector& binaryDirectories,
    const ea::string& temporaryDirectory, unsigned version)
    : Object(manager->GetContext())
    , binaryDirectories_(binaryDirectories)
    , temporaryDirectory_(AddTrailingSlash(temporaryDirectory))
    , version_(version)
{
    URHO3D_LOGINFO(
        "{} plugins enabled{}{}", plugins.size(), plugins.empty() ? "" : ": ", ea::string::joined(plugins, ";"));

    if (!temporaryDirectory_.empty() && !plugins.empty())
        CopyBinariesToTemporaryDirectory();

    for (const ea::string& name : plugins)
    {
        if (const WeakPtr<Plugin> application{manager->GetPlugin(name, false)})
        {
            const PluginInfo info{name, application};
            applications_.push_back(info);
            if (application->IsExecutable())
                mainApplications_.push_back(info);
        }
    }

    LoadPlugins();
}

PluginStack::~PluginStack()
{
    if (isStarted_)
        StopApplication();
    UnloadPlugins();
}

void PluginStack::CopyBinariesToTemporaryDirectory()
{
    URHO3D_PROFILE("CopyPlugins");

    auto fs = GetSubsystem<FileSystem>();

    if (!fs->CreateDirsRecursive(temporaryDirectory_))
    {
        URHO3D_LOGERROR("Failed to create directory '{}' for plugin hot-reloading", temporaryDirectory_);
        return;
    }

    unsigned numFilesCopied = 0;
    StringVector copiedBinaries;
    for (const ea::string& binaryDirectory : binaryDirectories_)
    {
        StringVector binaries;
        fs->ScanDir(binaries, binaryDirectory, Format("*{}", DYN_LIB_SUFFIX), SCAN_FILES);
#if URHO3D_SCRIPT_RUNTIME && !_WIN32
        // Include managed assemblies (DLLs) for non-Windows platforms with script runtime enabled.
        // Line above implicitly includes C# assembles on windows platforms, because DYN_LIB_SUFFIX is ".dll" on Windows.
        {
            StringVector managed;
            fs->ScanDir(managed, binaryDirectory, "*.dll", SCAN_FILES);
            binaries.insert(binaries.end(), managed.begin(), managed.end());
        }
#endif
        RemoveUnwantedBinaries(binaries);

        for (const ea::string& relativeFileName : binaries)
        {
            // The first directory wins on a name clash.
            if (copiedBinaries.contains(relativeFileName))
                continue;
            copiedBinaries.push_back(relativeFileName);

            if (!fs->Copy(binaryDirectory + relativeFileName, temporaryDirectory_ + relativeFileName))
            {
                URHO3D_LOGERROR("Failed to copy '{}' from binary directory '{}' to temporary directory '{}'",
                    relativeFileName, binaryDirectory, temporaryDirectory_);
                continue;
            }
            ++numFilesCopied;

            const ea::string relativePdbFileName = ReplaceExtension(relativeFileName, ".pdb");
            if (fs->FileExists(binaryDirectory + relativePdbFileName))
            {
                if (!fs->Copy(binaryDirectory + relativePdbFileName,
                        DynamicLibraryPluginInstance::GetTemporaryPdbName(temporaryDirectory_ + relativePdbFileName)))
                {
                    URHO3D_LOGERROR("Failed to copy '{}' from binary directory '{}' to temporary directory '{}'",
                        relativePdbFileName, binaryDirectory, temporaryDirectory_);
                    continue;
                }

                ++numFilesCopied;
            }
        }
    }

    URHO3D_LOGDEBUG("Copied {} files to temporary folder: {}", numFilesCopied, temporaryDirectory_);
}

void PluginStack::LoadPlugins()
{
    for (const PluginInfo& info : applications_)
    {
        // A plugin without reload support can stay loaded from the previous stack.
        if (info.plugin_ && !info.plugin_->IsLoaded())
            info.plugin_->LoadPlugin();
    }
}

void PluginStack::UnloadPlugins()
{
    for (const PluginInfo& info : ea::reverse(applications_))
    {
        // A plugin without reload support unloads on PluginManager destruction.
        if (info.plugin_ && info.plugin_->IsReloadSupported())
            info.plugin_->UnloadPlugin();
    }
}

Plugin* PluginStack::FindMainPlugin(const ea::string& mainPlugin) const
{
    if (!mainPlugin.empty())
    {
        for (const PluginInfo& info : mainApplications_)
        {
            if (info.name_ == mainPlugin)
                return info.plugin_.Get();
        }

        URHO3D_LOGWARNING("Cannot find main plugin '{}'", mainPlugin);
    }

    if (mainApplications_.size() > 1)
        URHO3D_LOGWARNING("Multiple main plugins found, using '{}'", mainApplications_.front().name_);

    if (!mainApplications_.empty())
        return mainApplications_.front().plugin_;

    return nullptr;
}

bool PluginStack::IsSuspendSupported() const
{
    const auto isSupported = [](const PluginInfo& info)
    {
        return !info.plugin_ || info.plugin_->IsSuspendSupported();
        //
    };
    return ea::all_of(applications_.begin(), applications_.end(), isSupported);
}

void PluginStack::StartApplication(const ea::string& mainPlugin)
{
    if (isStarted_)
    {
        URHO3D_ASSERT(0);
        return;
    }

    mainApplication_ = FindMainPlugin(mainPlugin);

    for (const PluginInfo& info : applications_)
    {
        if (info.plugin_)
            info.plugin_->StartApplication(info.plugin_ == mainApplication_);
    }
    isStarted_ = true;
}

SerializedPlugins PluginStack::SuspendApplication()
{
    SerializedPlugins data;
    if (!isStarted_)
    {
        URHO3D_ASSERT(0);
        return data;
    }

    isStarted_ = false;

    for (const PluginInfo& info : ea::reverse(applications_))
    {
        if (!info.plugin_)
            continue;

        BinaryOutputArchive archive{context_, data[info.name_]};
        info.plugin_->SuspendApplication(archive, version_);
    }
    return data;
}

void PluginStack::ResumeApplication(const SerializedPlugins& serializedPlugins)
{
    if (isStarted_)
    {
        URHO3D_ASSERT(0);
        return;
    }

    for (const PluginInfo& info : applications_)
    {
        if (!info.plugin_)
            continue;

        const auto iter = serializedPlugins.find(info.name_);
        if (iter == serializedPlugins.end())
            info.plugin_->ResumeApplication(nullptr, version_);
        else
        {
            const VectorBuffer& pluginData = iter->second;
            MemoryBuffer dataView{pluginData.GetBuffer()};
            BinaryInputArchive archive{context_, dataView};
            info.plugin_->ResumeApplication(&archive, version_);
        }
    }
    isStarted_ = true;
}

void PluginStack::StopApplication()
{
    if (!isStarted_)
    {
        URHO3D_ASSERT(0);
        return;
    }

    isStarted_ = false;

    for (const PluginInfo& info : ea::reverse(applications_))
    {
        if (info.plugin_)
            info.plugin_->StopApplication();
    }
}

Plugin* PluginStack::GetMainPlugin() const
{
    return mainApplication_;
}

void PluginManager::RegisterPlugin(const ea::string& name, PluginFactory factory)
{
    GetRegistry().emplace(name, factory);
}

PluginManager::PluginManager(Context* context)
    : Object(context)
    , enableAutoReload_(IsReloadingEnabled(context_))
    , binaryDirectory_(context_->GetSubsystem<FileSystem>()->GetProgramDir())
    , binaryDirectories_(GetPluginDirectories(context_, binaryDirectory_))
{
    // On Windows, copy plugins to temporary directory to avoid locking original files.
    if (enableAutoReload_)
        temporaryDirectoryBase_ = Format("{}.hotreload/", binaryDirectory_);

    if (clearTemporaryDirectories && !temporaryDirectoryBase_.empty())
    {
        clearTemporaryDirectories = false;

        auto fs = GetSubsystem<FileSystem>();
        fs->RemoveDir(temporaryDirectoryBase_, true);
        URHO3D_LOGDEBUG("Clearing temporary directory '{}' for hot-reloading", temporaryDirectoryBase_);
    }

    RestoreStack();

    for (const auto& [name, factory] : GetRegistry())
    {
        const auto application = factory(context_);
        application->SetPluginName(name);
        AddStaticPlugin(application);
    }

#if URHO3D_PLUGINS && URHO3D_SCRIPT_RUNTIME
    auto scriptBundlePlugin = MakeShared<ScriptBundlePluginInstance>(context_);
    scriptBundlePlugin->SetName("Automatic:Scripts");
    AddDynamicPlugin(scriptBundlePlugin);
#endif

    SubscribeToEvent(E_ENDFRAMEPRIVATE, [this] { Update(false); });
}

PluginManager::~PluginManager()
{
    for (const auto& [name, plugin] : dynamicPlugins_)
        plugin->Unload(true);

    // Could have called PerformUnload() above,
    // but this way we get a consistent log message informing that module was unloaded.
    Update(true);

    // Releasing pluginStack_ first stops all plugins and unloads the plugins that can use the static plugins.
    pluginStack_ = nullptr;

    for (const auto& [name, application] : staticPlugins_)
    {
        if (application->IsLoaded())
            application->UnloadPlugin();
    }
}

void PluginManager::SerializeInBlock(Archive& archive)
{
    SerializeOptionalValue(archive, "LoadedPlugins", loadedPlugins_);
    if (archive.IsInput())
        SetPluginsLoaded(loadedPlugins_);
}

void PluginManager::Reload()
{
    reloadPending_ = true;
}

void PluginManager::Commit()
{
    Update(false);
}

void PluginManager::StartApplication()
{
    // If StopApplication was called during this frame, it's okay to start again
    if ((pluginStack_->IsStarted() || startPending_) && !stopPending_)
    {
        // Already started
        URHO3D_ASSERT(0);
        return;
    }

    startPending_ = true;
}

void PluginManager::StopApplication()
{
    // If StartApplication was called during this frame, just cancel it
    if (startPending_)
    {
        startPending_ = false;
        return;
    }

    if (!pluginStack_->IsStarted() || stopPending_)
    {
        // Already stopped
        URHO3D_ASSERT(0);
        return;
    }

    stopPending_ = true;
}

void PluginManager::QuitApplication()
{
    if (quitApplication_)
        quitApplication_();
    else
        GetSubsystem<Engine>()->Exit();
}

void PluginManager::SetPluginsLoaded(const StringVector& plugins)
{
    ForEachPlugin([&](Plugin* application, const ea::string& name, unsigned)
    {
        if (application->IsLoaded() && !application->IsReloadSupported() && !plugins.contains(name))
            URHO3D_LOGWARNING("Plugin '{}' does not support reload. It stays loaded until restart", name);
    });

    loadedPlugins_ = plugins;
    reloadPending_ = true;
    listRevision_ = ea::max(1u, listRevision_ + 1);
}

bool PluginManager::IsPluginLoaded(const ea::string& name)
{
    Plugin* application = GetPlugin(name, true);
    return application && application->IsLoaded();
}

bool PluginManager::AddDynamicPlugin(PluginInstance* plugin)
{
#if URHO3D_PLUGINS && !URHO3D_STATIC
    const ea::string& name = plugin->GetName();
    if (dynamicPlugins_.contains(name) || staticPlugins_.contains(name))
    {
        URHO3D_ASSERTLOG(0, "Plugin name '{}' is already used", name);
        return false;
    }

    dynamicPlugins_.emplace(name, SharedPtr<PluginInstance>(plugin));

    URHO3D_LOGINFO("Added dynamic plugin '{}'", name);
    return true;
#else
    return false;
#endif
}

bool PluginManager::AddStaticPlugin(Plugin* plugin)
{
    const ea::string name = plugin->GetPluginName();
    if (dynamicPlugins_.contains(name) || staticPlugins_.contains(name))
    {
        URHO3D_ASSERTLOG(0, "Plugin name '{}' is already used", name);
        return false;
    }

    staticPlugins_.emplace(name, SharedPtr<Plugin>(plugin));

    URHO3D_LOGINFO("Loaded static plugin '{}'", name);
    return true;
}

PluginInstance* PluginManager::GetDynamicPlugin(const ea::string& name, bool ignoreUnloaded)
{
#if URHO3D_PLUGINS && !URHO3D_STATIC
    const auto iter = dynamicPlugins_.find(name);
    if (iter != dynamicPlugins_.end())
        return iter->second;
    if (ignoreUnloaded)
        return nullptr;

    auto plugin = MakeShared<DynamicLibraryPluginInstance>(context_);
    plugin->SetName(name);
    if (!AddDynamicPlugin(plugin))
        return nullptr;

    return plugin;
#else
    return nullptr;
#endif
}

Plugin* PluginManager::GetPlugin(const ea::string& name, bool ignoreUnloaded)
{
    const auto iter = staticPlugins_.find(name);
    if (iter != staticPlugins_.end())
        return iter->second;

    if (PluginInstance* dynamicPlugin = GetDynamicPlugin(name, ignoreUnloaded))
    {
        if (!dynamicPlugin->IsLoaded())
        {
            if (!dynamicPlugin->Load())
                return nullptr;
        }

        if (Plugin* application = dynamicPlugin->GetPlugin())
            return application;
    }

    return nullptr;
}

Plugin* PluginManager::GetMainPlugin() const
{
    if (pluginStack_)
        return pluginStack_->GetMainPlugin();
    return nullptr;
}

void PluginManager::DisposeStack()
{
    URHO3D_ASSERT(pluginStack_ != nullptr);

    SendEvent(E_BEGINPLUGINRELOAD);

    wasStarted_ = pluginStack_->IsStarted();
    if (wasStarted_)
        restoreBuffer_ = pluginStack_->SuspendApplication();
    pluginStack_ = nullptr;
}

void PluginManager::RestoreStack()
{
    URHO3D_ASSERT(pluginStack_ == nullptr);

    // TODO: We can avoid bumping this revision when binaries are the same
    temporaryDirectoryRevision = ea::max(1u, temporaryDirectoryRevision + 1);

    temporaryDirectory_ = !temporaryDirectoryBase_.empty()
        ? Format("{}{}/", temporaryDirectoryBase_, temporaryDirectoryRevision)
        : EMPTY_STRING;
    pluginStack_ = MakeShared<PluginStack>(
        this, loadedPlugins_, binaryDirectories_, temporaryDirectory_, temporaryDirectoryRevision);

    if (wasStarted_)
        pluginStack_->ResumeApplication(restoreBuffer_);
    restoreBuffer_.clear();
}

void PluginManager::Update(bool exiting)
{
    URHO3D_PROFILE("PluginManagerUpdate");

    // Stop plugins before doing anything else
    if (stopPending_)
    {
        pluginStack_->StopApplication();
        URHO3D_LOGINFO("Application is stopped with {} plugins", pluginStack_->GetNumPlugins());

        stopPending_ = false;
    }

    // If hot-reloading is enabled, check for reload
    if (!exiting && enableAutoReload_ && (reloadTimer_.GetMSec(false) >= reloadIntervalMs_))
    {
        CheckOutOfDatePlugins();
        if (pluginsOutOfDate_ && !IsReloadBlocked())
            reloadPending_ = true;
        reloadTimer_.Reset();
    }

    // Unload plugins gracefully
    if (reloadPending_)
        DisposeStack();

    for (const auto& [name, plugin] : dynamicPlugins_)
    {
        if ((reloadPending_ || plugin->IsUnloading()) && !IsKeptOnReload(*plugin))
            PerformPluginUnload(plugin);
    }

    reloadPending_ = false;

    ea::erase_if(dynamicPlugins_, [&](const auto& item) { return CheckAndRemoveUnloadedPlugin(item.second); });

    if (exiting)
        return;

    // Reload and restart
    if (!pluginStack_)
    {
        RestoreStack();
        SendEvent(E_ENDPLUGINRELOAD);
    }

    if (startPending_)
    {
        auto engine = GetSubsystem<Engine>();
        pluginStack_->StartApplication(engine->GetParameter(EP_MAIN_PLUGIN).GetString());
        URHO3D_LOGINFO("Application is started with {} plugins", pluginStack_->GetNumPlugins());

        startPending_ = false;
    }
}

void PluginManager::CheckOutOfDatePlugins()
{
    const auto isOutOfDate = [](const auto& elem)
    { return !IsKeptOnReload(*elem.second) && elem.second->IsOutOfDate(); };
    pluginsOutOfDate_ = ea::any_of(dynamicPlugins_.begin(), dynamicPlugins_.end(), isOutOfDate);
}

bool PluginManager::IsReloadBlocked(ea::string* reason) const
{
    if (pluginStack_ && pluginStack_->IsStarted() && !pluginStack_->IsSuspendSupported())
    {
        if (reason)
            *reason = "Started plugins don't support hot-reload, stop playing";
        return true;
    }

    const auto fs = GetSubsystem<FileSystem>();
    if (fs->FileExists(binaryDirectory_ + ".noreload"))
    {
        if (reason)
            *reason = "CMake build in progress, wait";
        return true;
    }

#ifdef URHO3D_PROFILING
    if (tracy::GetProfiler().IsConnected())
    {
        if (reason)
            *reason = "Profiler is connected, disconnect TracyClient from this application";
        return true;
    }
#endif

    const auto isBinaryReady = [](const auto& elem) { return elem.second->IsReadyToReload(); };
    if (!ea::all_of(dynamicPlugins_.begin(), dynamicPlugins_.end(), isBinaryReady))
    {
        if (reason)
            *reason = "Binaries cannot be loaded";
        return true;
    }

    return false;
}

void PluginManager::PerformPluginUnload(PluginInstance* plugin)
{
    if (pluginStack_)
        DisposeStack();

    plugin->PerformUnload();
}

bool PluginManager::CheckAndRemoveUnloadedPlugin(PluginInstance* plugin)
{
    if (!plugin->IsUnloading())
        return false;

    URHO3D_LOGINFO("Unloaded plugin '{}'", GetFileNameAndExtension(plugin->GetName()));
    return true;
}

StringVector PluginManager::ScanAvailableModules()
{
    StringVector result;

#if !URHO3D_STATIC
    auto fs = context_->GetSubsystem<FileSystem>();

    StringVector files;
    for (const ea::string& dir : binaryDirectories_)
    {
        StringVector dirFiles;
        fs->ScanDir(dirFiles, dir, "*.*", SCAN_FILES);
        for (const ea::string& file : dirFiles)
            files.push_back(dir + file);
    }

    // Remove deleted plugin files.
    for (const ea::string& key : pluginInfoCache_.keys())
    {
        if (!files.contains(key))
            pluginInfoCache_.erase(key);
    }

    for (const ea::string& file : files)
    {
        // Native plugins will rename main file and append version after base name.
        const ea::string baseName = PathToName(file);
        if (baseName.empty() || IsDigit(static_cast<unsigned int>(baseName.back())) || result.contains(baseName))
            continue;

        DynamicLibraryInfo& info = pluginInfoCache_[file];

        const unsigned currentModificationTime = fs->GetLastModifiedTime(file);

        if (info.lastModificationTime_ != currentModificationTime)
        {
            // Parse file only if it is outdated or was not parsed already.
            info.lastModificationTime_ = currentModificationTime;
            info.pluginType_ = DynamicLibrary::ReadModuleInformation(context_, file);
        }

        if (info.pluginType_ == MODULE_INVALID)
            continue;

        result.push_back(baseName);
    }
#endif

    return result;
}

StringVector PluginManager::EnumerateLoadedModules()
{
    StringVector result;
    ForEachPlugin([&](Plugin* application, const ea::string& name, unsigned version)
    {
        result.push_back(name);
    });
    return result;
}

}
