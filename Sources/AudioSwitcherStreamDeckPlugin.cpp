//==============================================================================
/**
@file       AudioSwitcherStreamDeckPlugin.cpp

@brief      CPU plugin

@copyright  (c) 2018, Corsair Memory, Inc.
@copyright  (c) 2018-present, Fred Emmott.
      This source code is licensed under the MIT-style license found in the
LICENSE file.

**/
//==============================================================================

#include "AudioSwitcherStreamDeckPlugin.h"

#include <AudioDevices/AudioDevices.h>
#include <StreamDeckSDK/EPLJSONUtils.h>
#include <StreamDeckSDK/ESDConnectionManager.h>
#include <StreamDeckSDK/ESDLogger.h>

#include <chrono>

#ifdef _MSC_VER
#include <objbase.h>
#endif

#include "audio_json.h"

using namespace FredEmmott::Audio;
using json = nlohmann::json;

namespace {
constexpr std::string_view SET_ACTION_ID{
  "com.fredemmott.audiooutputswitch.set"};
constexpr std::string_view TOGGLE_ACTION_ID{
  "com.fredemmott.audiooutputswitch.toggle"};

// Plugging in a device or waking monitors fires a burst of events
constexpr auto REFRESH_DEBOUNCE = std::chrono::milliseconds(500);

}// namespace

AudioSwitcherStreamDeckPlugin::AudioSwitcherStreamDeckPlugin() {
#ifdef _MSC_VER
  CoInitializeEx(
    NULL, COINIT_MULTITHREADED);// initialize COM for the main thread
#endif
}

AudioSwitcherStreamDeckPlugin::~AudioSwitcherStreamDeckPlugin() {
  // Unregister OS callbacks before members they reference go away
  mDefaultChangeCallback = {};
  mPlugEventCallback = {};
}

void AudioSwitcherStreamDeckPlugin::EnsureInitialized() {
  if (mAsioContext) {
    return;
  }
  mAsioContext = mConnectionManager->GetAsioContext();
  mRefreshTimer = std::make_unique<asio::steady_timer>(*mAsioContext);

  mDefaultChangeCallback = AddDefaultAudioDeviceChangeCallback(
    [this](
      AudioDeviceDirection direction,
      AudioDeviceRole role,
      const std::string& device) {
      PostToPluginThread([=, this]() {
        OnDefaultDeviceChanged(direction, role, device);
      });
    });
  // Endpoints appearing/disappearing, e.g. a monitor landing on a different
  // GPU audio pin after boot, so buttons don't stay in an error state
  mPlugEventCallback = AddAudioDevicePlugEventCallback(
    [this](AudioDevicePlugEvent, const std::string&) {
      PostToPluginThread([this]() { ScheduleRefreshAllButtons(); });
    });
}

void AudioSwitcherStreamDeckPlugin::PostToPluginThread(
  std::function<void()> fun) {
  asio::post(*mAsioContext, std::move(fun));
}

void AudioSwitcherStreamDeckPlugin::OnDefaultDeviceChanged(
  AudioDeviceDirection direction,
  AudioDeviceRole role,
  const std::string& device) {
  for (const auto& [context, button]: mButtons) {
    if (
      button.settings.direction == direction && button.settings.role == role) {
      UpdateState(button, device);
    }
  }
}

void AudioSwitcherStreamDeckPlugin::ScheduleRefreshAllButtons() {
  mRefreshTimer->expires_after(REFRESH_DEBOUNCE);
  mRefreshTimer->async_wait([this](const asio::error_code& ec) {
    if (!ec) {
      RefreshAllButtons();
    }
  });
}

void AudioSwitcherStreamDeckPlugin::RefreshAllButtons() {
  ESDDebug("Audio devices changed, refreshing {} buttons", mButtons.size());
  const auto inputs = GetAudioDeviceList(AudioDeviceDirection::INPUT);
  const auto outputs = GetAudioDeviceList(AudioDeviceDirection::OUTPUT);
  for (auto& [context, button]: mButtons) {
    ResolveDevices(
      button,
      button.settings.direction == AudioDeviceDirection::INPUT ? inputs
                                                               : outputs);
    UpdateState(button);
  }
}

void AudioSwitcherStreamDeckPlugin::SystemDidWakeUp() {
  EnsureInitialized();
  ScheduleRefreshAllButtons();
}

void AudioSwitcherStreamDeckPlugin::ApplySettings(
  Button& button,
  const json& settings) {
  button.rawSettings = settings.is_object() ? settings : json::object();
  button.settings = {};
  button.settings = button.rawSettings;
}

void AudioSwitcherStreamDeckPlugin::ResolveDevices(Button& button) {
  ResolveDevices(button, GetAudioDeviceList(button.settings.direction));
}

void AudioSwitcherStreamDeckPlugin::ResolveDevices(
  Button& button,
  const AudioDeviceList& devices) {
  auto& settings = button.settings;
  bool settingsChanged = false;

  const auto resolve = [&](
                         AudioDeviceInfo& saved,
                         std::string& resolvedID,
                         const char* labelKey) {
    const auto resolved = ResolveDevice(saved, settings.matchStrategy, devices);
    resolvedID = resolved.id;

    const auto it = devices.find(resolved.id);
    if (it == devices.end()) {
      return;
    }
    const auto& current = it->second;
    // Persist when Windows moved the device to a new endpoint ID, or to
    // backfill details older versions did not save (names, container ID).
    const bool movedEndpoint = resolved.match == DeviceMatch::SamePhysicalDevice;
    const bool backfill = resolved.match == DeviceMatch::SavedID
      && (saved.displayName.empty()
          || (saved.containerID.empty() && !current.containerID.empty()));
    if (!(movedEndpoint || backfill)) {
      return;
    }
    if (movedEndpoint) {
      ESDLog(
        "'{}' moved from endpoint {} to {}",
        current.displayName,
        saved.id,
        current.id);
    }
    saved = current;
    button.rawSettings[labelKey] = current.displayName;
    settingsChanged = true;
  };

  resolve(settings.primaryDevice, button.primaryID, "primaryLabel");
  resolve(settings.secondaryDevice, button.secondaryID, "secondaryLabel");

  if (settingsChanged) {
    button.rawSettings.update(json(settings));
    ESDDebug("Saving updated settings: {}", button.rawSettings.dump());
    mConnectionManager->SetSettings(button.rawSettings, button.context);
  }
}

void AudioSwitcherStreamDeckPlugin::UpdateState(const Button& button) {
  UpdateState(
    button,
    GetDefaultAudioDeviceID(button.settings.direction, button.settings.role));
}

void AudioSwitcherStreamDeckPlugin::UpdateState(
  const Button& button,
  const std::string& activeDevice) {
  if (button.action == SET_ACTION_ID) {
    mConnectionManager->SetState(
      activeDevice == button.primaryID ? 0 : 1, button.context);
    return;
  }

  if (activeDevice == button.primaryID) {
    mConnectionManager->SetState(0, button.context);
    return;
  }

  if (activeDevice == button.secondaryID) {
    mConnectionManager->SetState(1, button.context);
    return;
  }

  mConnectionManager->ShowAlertForContext(button.context);
}

void AudioSwitcherStreamDeckPlugin::KeyUpForAction(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  ESDDebug("{}: {}", __FUNCTION__, inPayload.dump());
  EnsureInitialized();

  const auto it = mButtons.find(inContext);
  if (it == mButtons.end() || !inPayload.contains("settings")) {
    return;
  }
  auto& button = it->second;
  ApplySettings(button, inPayload.at("settings"));
  // Always re-resolve: endpoints may have changed since the last event
  ResolveDevices(button);

  const auto& settings = button.settings;
  const auto activeDevice
    = GetDefaultAudioDeviceID(settings.direction, settings.role);
  // Decide from the real default device rather than the button's displayed
  // state, which the Stream Deck flips on every press and can be stale.
  const auto deviceID
    = (inAction == SET_ACTION_ID || activeDevice != button.primaryID)
    ? button.primaryID
    : button.secondaryID;

  if (deviceID.empty()) {
    ESDDebug("Doing nothing, no device ID");
    UpdateState(button, activeDevice);
    return;
  }

  if (deviceID == activeDevice) {
    ESDDebug("Already set, nothing to do");
    // Undo the Stream Deck's automatic state change
    UpdateState(button, activeDevice);
    return;
  }

  if (GetAudioDeviceState(deviceID) != AudioDeviceState::CONNECTED) {
    ESDLog("Device {} is not connected", deviceID);
    UpdateState(button, activeDevice);
    mConnectionManager->ShowAlertForContext(inContext);
    return;
  }

  ESDDebug("Setting device to {}", deviceID);
  SetDefaultAudioDeviceID(settings.direction, settings.role, deviceID);

  const auto newActiveDevice
    = GetDefaultAudioDeviceID(settings.direction, settings.role);
  UpdateState(button, newActiveDevice);
  if (newActiveDevice != deviceID) {
    ESDLog("Failed to set default device to {}", deviceID);
    mConnectionManager->ShowAlertForContext(inContext);
  }
}

void AudioSwitcherStreamDeckPlugin::WillAppearForAction(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  EnsureInitialized();

  auto& button = mButtons[inContext];
  button = {.action = inAction, .context = inContext};

  if (!inPayload.contains("settings")) {
    return;
  }
  ApplySettings(button, inPayload.at("settings"));
  ResolveDevices(button);
  UpdateState(button);
}

void AudioSwitcherStreamDeckPlugin::WillDisappearForAction(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  mButtons.erase(inContext);
}

void AudioSwitcherStreamDeckPlugin::DidReceiveSettings(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  WillAppearForAction(inAction, inContext, inPayload, inDeviceID);
}

void AudioSwitcherStreamDeckPlugin::SendToPlugin(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  const auto event = EPLJSONUtils::GetStringByName(inPayload, "event");
  ESDDebug("Received event {}", event);

  if (event != "getDeviceList") {
    return;
  }

  json response {
    {"event", event},
    {"outputDevices", GetAudioDeviceList(AudioDeviceDirection::OUTPUT)},
    {"inputDevices", GetAudioDeviceList(AudioDeviceDirection::INPUT)},
  };
  // Hand the property inspector the up-to-date settings, so it selects the
  // device's current endpoint instead of a stale one it was opened with.
  if (const auto it = mButtons.find(inContext);
      it != mButtons.end() && it->second.rawSettings.contains("direction")) {
    ResolveDevices(it->second);
    response["settings"] = it->second.rawSettings;
  }
  mConnectionManager->SendToPropertyInspector(inAction, inContext, response);
}
