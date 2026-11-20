// Copyright (c) 2017-2026 the rbfx project.
// This work is licensed under the terms of the MIT license.
// For a copy, see <https://opensource.org/licenses/MIT> or the accompanying LICENSE file.

#include "Urho3D/Precompiled.h"

#include "Urho3D/RmlUI/RmlEventListeners.h"

#include "Urho3D/Audio/Sound.h"
#include "Urho3D/Audio/SoundSource.h"
#include "Urho3D/Core/Context.h"
#include "Urho3D/IO/Log.h"
#include "Urho3D/Resource/JSONFile.h"
#include "Urho3D/Resource/ResourceCache.h"
#include "Urho3D/RmlUI/RmlScriptCallParser.h"
#include "Urho3D/RmlUI/RmlUI.h"
#include "Urho3D/RmlUI/RmlUIComponent.h"
#include "Urho3D/Scene/Node.h"

#include <climits>
#include <regex>

#include "Urho3D/DebugNew.h"

namespace Urho3D
{

namespace Detail
{

namespace
{

StringVector ParsePipe(ea::string_view str)
{
    StringVector result;
    result.push_back(EMPTY_STRING);

    bool isQuoted = false;
    bool isEscaped = false;
    for (char ch : str)
    {
        if (isQuoted && isEscaped)
            isEscaped = false;
        else if (isQuoted && ch == '\\')
            isEscaped = true;
        else if (ch == '\'')
            isQuoted = !isQuoted;
        else if (!isQuoted && ch == ';')
        {
            result.push_back(EMPTY_STRING);
            continue;
        }
        result.back() += ch;
    }

    for (auto& str : result)
        str.trim();
    ea::erase_if(result, [](const ea::string& str) { return str.empty(); });
    return result;
}

ea::optional<ea::pair<ea::string, float>> ParseSound(ea::string_view str)
{
    static const std::regex r(R"(\s*(\d+%)?\s*(.+)\s*)");

    std::cmatch match;
    if (!std::regex_match(str.begin(), str.end(), match, r))
        return ea::nullopt;

    const ea::string resource = match.str(2).c_str();
    const float volume = match.str(1).empty() ? 1.0f : FromString<int>(match.str(1).c_str()) / 100.0f;
    return ea::make_pair(resource, volume);
}

Variant ToVariant(const JSONValue& json)
{
    switch (json.GetValueType())
    {
    case JSON_NULL: return Variant();
    case JSON_BOOL: return json.GetBool();
    case JSON_NUMBER:
    {
        switch (json.GetNumberType())
        {
        case JSONNT_NAN: return Variant(NAN);
        case JSONNT_INT: return json.GetInt();
        case JSONNT_UINT: return json.GetUInt();
        case JSONNT_FLOAT_DOUBLE: return json.GetFloat();
        default: assert(0); break;
        }
        break;
    }
    case JSON_STRING: return json.GetString();
    case JSON_ARRAY:
    {
        VariantVector array;
        for (int i = 0; i < json.Size(); i++)
            array.push_back(ToVariant(json[i]));
        return array;
    }
    case JSON_OBJECT:
    {
        VariantMap map;
        for (auto it : json)
            map[it.first] = ToVariant(it.second);
        return map;
    }
    default:
        assert(0);
        break;
    }
    return Variant();
}

ea::pair<ea::string, VariantMap> ParseEvent(ea::string_view str)
{
    const ea::string_view::size_type pos = str.find('(');
    if (pos == ea::string_view::npos)
        return ea::make_pair(ea::string(str).trimmed(), VariantMap{});

    // TODO(ui): support event parameters (in JSON?)
    URHO3D_LOGWARNING("TODO: Event parameters are not supported yet");

    const auto eventName = ea::string(str.substr(0, pos)).trimmed();
    return ea::make_pair(eventName, VariantMap{});
}

}

Rml::EventListener* CreateSingleEventListener(ea::string_view value, Rml::Element* element)
{
    static const ea::string_view soundPrefix = "sound:";
    static const ea::string_view eventPrefix = "event:";

    if (value.starts_with(soundPrefix))
        return SoundEventListener::CreateInstancer(value.substr(soundPrefix.size()), element);
    else if (value.starts_with(eventPrefix))
        return CustomEventListener::CreateInstancer(value.substr(eventPrefix.size()), element);
    else if (RmlUI::GetScriptHost())
        return ScriptCallEventListener::CreateInstancer(value, element);
    else
    {
        URHO3D_LOGWARNING("Unknown event '{}'", value);
        return nullptr;
    }
}

Rml::EventListener* PipeEventListener::CreateInstancer(ea::string_view value, Rml::Element* element)
{
    const StringVector parsed = ParsePipe(value);

    EventListenerVector listeners;
    for (const auto& str : parsed)
    {
        ea::unique_ptr<Rml::EventListener> listener{CreateSingleEventListener(str, element)};
        if (listener)
            listeners.push_back(ea::move(listener));
    }

    if (listeners.empty())
        return nullptr;
    else if (listeners.size() == 1)
        return listeners[0].release();
    else
        return new PipeEventListener(ea::move(listeners));
}

PipeEventListener::PipeEventListener(EventListenerVector&& listeners)
    : listeners_(ea::move(listeners))
{
}

void PipeEventListener::ProcessEvent(Rml::Event& event)
{
    for (auto& listener : listeners_)
        listener->ProcessEvent(event);
}

void PipeEventListener::OnDetach(Rml::Element* element)
{
    delete this;
}

Rml::EventListener* SoundEventListener::CreateInstancer(ea::string_view value, Rml::Element* element)
{
    const auto parsed = ParseSound(value);
    if (!parsed)
    {
        URHO3D_LOGWARNING("Invalid syntax of sound event: '{}'", value);
        return nullptr;
    }

    const auto& [soundResource, volume] = *parsed;
    return new SoundEventListener(soundResource, volume);
}

SoundEventListener::SoundEventListener(const ea::string& soundResource, float volume)
    : soundResource_(soundResource)
    , volume_(volume)
{
}

void SoundEventListener::ProcessEvent(Rml::Event& event)
{
    if (soundNode_ == nullptr)
    {
        // At the time event listener is instantiated, element is not added to DOM, so it does not have rml context set and we have no means
        // to find Urho3D::Context. That is why initialization of these objects is delayed until first event invocation.
        Detail::RmlContext* rmlContext = static_cast<Detail::RmlContext*>(event.GetTargetElement()->GetContext());
        RmlUI* ui = rmlContext->GetOwnerSubsystem();
        Context* context = ui->GetContext();
        soundNode_ = MakeShared<Node>(context);
        soundPlayer_ = soundNode_->CreateComponent<SoundSource>();
        soundPlayer_->SetGain(volume_);
        soundPlayer_->SetIgnoreSceneTimeScale(true);
    }

    ResourceCache* cache = soundNode_->GetSubsystem<ResourceCache>();
    if (Sound* sound = cache->GetResource<Sound>(soundResource_))
        soundPlayer_->Play(sound);
}

void SoundEventListener::OnDetach(Rml::Element* element)
{
    (void)element;
    delete this;
}

Rml::EventListener* CustomEventListener::CreateInstancer(ea::string_view value, Rml::Element* element)
{
    const auto& [eventType, eventParams] = ParseEvent(value);
    return new CustomEventListener(eventType, eventParams);
}

CustomEventListener::CustomEventListener(const ea::string& eventType, const VariantMap& eventData)
    : eventType_(eventType)
    , eventData_(eventData)
{
}

void CustomEventListener::ProcessEvent(Rml::Event& event)
{
    Detail::RmlContext* context = static_cast<Detail::RmlContext*>(event.GetCurrentElement()->GetContext());
    RmlUI* ui = context->GetOwnerSubsystem();
    VariantMap& args = ui->GetEventDataMap();
    args.insert(eventData_.begin(), eventData_.end());
    args["_Element"] = event.GetCurrentElement();
    args["_Phase"] = (int)event.GetPhase();
    args["_IsPropagating"] = event.IsPropagating();
    ui->SendEvent(eventType_, args);
}

void CustomEventListener::OnDetach(Rml::Element* element)
{
    delete this;
}

Rml::EventListener* ScriptCallEventListener::CreateInstancer(ea::string_view value, Rml::Element* element)
{
    ParsedCall parsed;
    ParseCallError error;
    if (!ParseScriptCall(std::string_view(value.data(), value.size()), parsed, error))
    {
        URHO3D_LOGWARNING("Invalid syntax of script call '{}' at position {}: {}", value, error.position_,
            error.message_.c_str());
        return nullptr;
    }

    RmlScriptCall call;
    call.function_ = parsed.function_.c_str();
    call.source_ = ea::string(value.data(), value.size());
    for (const ParsedArg& arg : parsed.args_)
    {
        Variant variant;
        RmlScriptArgKind kind = RmlScriptArgKind::Value;
        switch (arg.kind_)
        {
        case ParsedArgKind::Int:
            if (arg.int_ >= INT_MIN && arg.int_ <= INT_MAX)
                variant = static_cast<int>(arg.int_);
            else
                variant = static_cast<long long>(arg.int_);
            break;
        case ParsedArgKind::Float: variant = arg.float_; break;
        case ParsedArgKind::Bool: variant = arg.bool_; break;
        case ParsedArgKind::String: variant = ea::string(arg.text_.data(), arg.text_.size()); break;
        case ParsedArgKind::Event: kind = RmlScriptArgKind::Event; break;
        case ParsedArgKind::This: kind = RmlScriptArgKind::This; break;
        case ParsedArgKind::Target: kind = RmlScriptArgKind::Target; break;
        case ParsedArgKind::Document: kind = RmlScriptArgKind::Document; break;
        case ParsedArgKind::ElementId:
            kind = RmlScriptArgKind::ElementId;
            variant = ea::string(arg.text_.data(), arg.text_.size());
            break;
        }
        call.args_.push_back(variant);
        call.kinds_.push_back(kind);
    }
    return new ScriptCallEventListener(ea::move(call));
}

ScriptCallEventListener::ScriptCallEventListener(RmlScriptCall&& call)
    : call_(ea::move(call))
{
}

void ScriptCallEventListener::ProcessEvent(Rml::Event& event)
{
    if (RmlScriptHost* host = RmlUI::GetScriptHost())
        host->ProcessScriptCall(call_, event);
}

void ScriptCallEventListener::OnDetach(Rml::Element* element)
{
    delete this;
}

}

}
