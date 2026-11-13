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

#include <array>
#include <thread>

#ifdef _MSC_VER
#include <objbase.h>
#endif

#include "audio_json.h"

using namespace FredEmmott::Audio;
using json = nlohmann::json;
using namespace std::chrono_literals;

namespace {
constexpr std::string_view SET_ACTION_ID{
  "com.fredemmott.audiooutputswitch.set"};
constexpr std::string_view TOGGLE_ACTION_ID{
  "com.fredemmott.audiooutputswitch.toggle"};

// Plugging in a device or waking monitors fires a burst of events
constexpr auto REFRESH_DEBOUNCE = 500ms;

// Confirming a switch: poll until the new default is reported and audio has
// moved, or give up and show whatever Windows reports.
constexpr auto SWITCH_POLL_INTERVAL = 100ms;
constexpr auto SWITCH_TIMEOUT = 10s;
// Ticks the previous device must stay silent to count as "audio moved away"
constexpr unsigned QUIET_TICKS_REQUIRED = 3;
constexpr float SILENCE_PEAK = 0.0001f;
constexpr unsigned TICKS_PER_PROGRESS_FRAME = 3;
constexpr std::array<std::string_view, 3> PROGRESS_FRAMES {
  "\xC2\xB7",// ·
  "\xC2\xB7\xC2\xB7",
  "\xC2\xB7\xC2\xB7\xC2\xB7",
};

long long Milliseconds(std::chrono::steady_clock::duration duration) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(duration)
    .count();
}

class ScopedCOM {
 public:
  ScopedCOM() {
#ifdef _MSC_VER
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#endif
  }
  ~ScopedCOM() {
#ifdef _MSC_VER
    CoUninitialize();
#endif
  }
};

// The device the button considers active; for ALL the default device decides
std::string GetActiveDevice(const ButtonSettings& settings) {
  return GetDefaultAudioDeviceID(
    settings.direction, AudioDeviceRoles(settings.role).front());
}

// Whether `deviceID` is the default for every role the button sets
bool IsActiveForAllRoles(
  const ButtonSettings& settings,
  const std::string& deviceID) {
  for (const auto role: AudioDeviceRoles(settings.role)) {
    if (GetDefaultAudioDeviceID(settings.direction, role) != deviceID) {
      return false;
    }
  }
  return true;
}

std::string DisplayName(const AudioDeviceList& devices, const std::string& id) {
  if (id.empty()) {
    return "(none)";
  }
  const auto it = devices.find(id);
  return it == devices.end() ? id : it->second.displayName;
}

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
    if (button.settings.direction != direction) {
      continue;
    }
    const auto roles = AudioDeviceRoles(button.settings.role);
    if (std::ranges::find(roles, role) == roles.end()) {
      continue;
    }
    // With ALL, the default role decides, which isn't necessarily `role`
    UpdateState(button);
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
    if (resolved.match == DeviceMatch::SameName && current.id != saved.id) {
      ESDLog(
        "Using '{}' for '{}' (name match, not saved)",
        current.displayName,
        saved.displayName);
    }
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
    mConnectionManager->SetSettings(button.rawSettings, button.context);
  }
}

void AudioSwitcherStreamDeckPlugin::UpdateState(const Button& button) {
  if (button.pending) {
    return;
  }
  UpdateState(button, GetActiveDevice(button.settings));
}

void AudioSwitcherStreamDeckPlugin::UpdateState(
  const Button& button,
  const std::string& activeDevice) {
  // A switching key keeps its old state until the switch is confirmed
  if (button.pending) {
    return;
  }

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
  EnsureInitialized();

  const auto it = mButtons.find(inContext);
  if (it == mButtons.end() || !inPayload.contains("settings")) {
    return;
  }
  auto& button = it->second;
  if (button.pending) {
    ESDLog("Key pressed while still switching, ignoring");
    return;
  }

  ApplySettings(button, inPayload.at("settings"));
  // Always re-resolve: endpoints may have changed since the last event
  const auto devices = GetAudioDeviceList(button.settings.direction);
  ResolveDevices(button, devices);

  const auto& settings = button.settings;
  const auto activeDevice = GetActiveDevice(settings);
  // Decide from the real default device rather than the key's displayed
  // state, which may be stale.
  const auto target
    = (inAction == SET_ACTION_ID || activeDevice != button.primaryID)
    ? button.primaryID
    : button.secondaryID;

  ESDLog(
    "Key pressed: active '{}', target '{}'",
    DisplayName(devices, activeDevice),
    DisplayName(devices, target));

  if (target.empty()) {
    UpdateState(button, activeDevice);
    return;
  }

  if (IsActiveForAllRoles(settings, target)) {
    UpdateState(button, activeDevice);
    return;
  }

  if (GetAudioDeviceState(target) != AudioDeviceState::CONNECTED) {
    ESDLog("'{}' is not connected", DisplayName(devices, target));
    UpdateState(button, activeDevice);
    mConnectionManager->ShowAlertForContext(inContext);
    return;
  }

  StartSwitch(button, target, activeDevice, DisplayName(devices, target));
}

void AudioSwitcherStreamDeckPlugin::StartSwitch(
  Button& button,
  const std::string& target,
  const std::string& previous,
  const std::string& targetName) {
  const auto switchID = ++mNextSwitchID;
  button.pending = PendingSwitch {
    .id = switchID,
    .target = target,
    .previous = previous,
    .targetName = targetName,
    .start = Clock::now(),
  };
  mConnectionManager->SetTitle(
    std::string {PROGRESS_FRAMES.front()},
    button.context,
    kESDSDKTarget_HardwareAndSoftware);

  // Setting the default device can block for a while, e.g. while a monitor's
  // audio wakes up; keep it off the plugin thread so the key stays animated.
  std::thread(
    [this,
     context = button.context,
     switchID,
     direction = button.settings.direction,
     roles = AudioDeviceRoles(button.settings.role),
     target]() {
      ScopedCOM com;
      const auto start = Clock::now();
      for (const auto role: roles) {
        SetDefaultAudioDeviceID(direction, role, target);
      }
      const auto duration = Clock::now() - start;
      PostToPluginThread([this, context, switchID, duration]() {
        if (auto button = FindSwitchingButton(context, switchID)) {
          button->pending->requestDuration = duration;
        }
      });
    })
    .detach();

  ScheduleSwitchTick(button.context, switchID);
}

AudioSwitcherStreamDeckPlugin::Button*
AudioSwitcherStreamDeckPlugin::FindSwitchingButton(
  const std::string& context,
  uint64_t switchID) {
  const auto it = mButtons.find(context);
  if (
    it == mButtons.end() || !it->second.pending
    || it->second.pending->id != switchID) {
    return nullptr;
  }
  return &it->second;
}

void AudioSwitcherStreamDeckPlugin::ScheduleSwitchTick(
  const std::string& context,
  uint64_t switchID) {
  auto timer
    = std::make_shared<asio::steady_timer>(*mAsioContext, SWITCH_POLL_INTERVAL);
  timer->async_wait(
    [this, timer, context, switchID](const asio::error_code& ec) {
      if (!ec) {
        OnSwitchTick(context, switchID);
      }
    });
}

void AudioSwitcherStreamDeckPlugin::OnSwitchTick(
  const std::string& context,
  uint64_t switchID) {
  auto button = FindSwitchingButton(context, switchID);
  if (!button) {
    return;
  }
  auto& pending = *button->pending;
  const auto elapsed = Clock::now() - pending.start;

  ++pending.ticks;
  if (pending.ticks % TICKS_PER_PROGRESS_FRAME == 0) {
    const auto frame
      = (pending.ticks / TICKS_PER_PROGRESS_FRAME) % PROGRESS_FRAMES.size();
    mConnectionManager->SetTitle(
      std::string {PROGRESS_FRAMES[frame]},
      context,
      kESDSDKTarget_HardwareAndSoftware);
  }

  if (pending.requestDuration) {
    const bool defaultSet = IsActiveForAllRoles(button->settings, pending.target);
    if (defaultSet && !pending.defaultConfirmedAfter) {
      pending.defaultConfirmedAfter = elapsed;
    }

    const auto targetPeak = GetAudioDevicePeak(pending.target);
    if (targetPeak.has_value() && *targetPeak > SILENCE_PEAK) {
      pending.audioArrived = true;
    }
    const auto previousPeak = pending.previous.empty()
      ? result<float> {unexpect, Error::DEVICE_NOT_AVAILABLE}
      : GetAudioDevicePeak(pending.previous);
    if (!previousPeak.has_value() || *previousPeak <= SILENCE_PEAK) {
      ++pending.previousQuietTicks;
    } else {
      pending.previousQuietTicks = 0;
      pending.maxPreviousPeak = std::max(pending.maxPreviousPeak, *previousPeak);
    }

    // Without level meters (e.g. macOS), the reported default has to do
    const bool audioMoved = !targetPeak.has_value() || pending.audioArrived
      || pending.previousQuietTicks >= QUIET_TICKS_REQUIRED;
    if (defaultSet && audioMoved) {
      FinishSwitch(*button, false);
      return;
    }
  }

  if (elapsed >= SWITCH_TIMEOUT) {
    FinishSwitch(*button, true);
    return;
  }
  ScheduleSwitchTick(context, switchID);
}

void AudioSwitcherStreamDeckPlugin::FinishSwitch(Button& button, bool timedOut) {
  const auto pending = std::move(*button.pending);
  button.pending.reset();

  const auto total = Milliseconds(Clock::now() - pending.start);
  const auto request = pending.requestDuration
    ? std::to_string(Milliseconds(*pending.requestDuration)) + "ms"
    : std::string {"still running"};
  const auto defaultAfter = pending.defaultConfirmedAfter
    ? std::to_string(Milliseconds(*pending.defaultConfirmedAfter)) + "ms"
    : std::string {"never"};
  const char* audio = pending.audioArrived ? "playing on new device"
    : pending.previousQuietTicks >= QUIET_TICKS_REQUIRED
    ? "previous device quiet"
    : "still playing on previous device";

  if (timedOut) {
    ESDLog(
      "Switch to '{}' NOT confirmed after {}ms: Windows call {}, default "
      "reported after {}, audio {} (peak {:.3f})",
      pending.targetName,
      total,
      request,
      defaultAfter,
      audio,
      pending.maxPreviousPeak);
  } else {
    ESDLog(
      "Switched to '{}' in {}ms: Windows call {}, default reported after {}, "
      "audio {}",
      pending.targetName,
      total,
      request,
      defaultAfter,
      audio);
  }

  mConnectionManager->SetTitle(
    "", button.context, kESDSDKTarget_HardwareAndSoftware);
  const auto active = GetActiveDevice(button.settings);
  UpdateState(button, active);
  if (!IsActiveForAllRoles(button.settings, pending.target)) {
    mConnectionManager->ShowAlertForContext(button.context);
  }
}

void AudioSwitcherStreamDeckPlugin::WillAppearForAction(
  const std::string& inAction,
  const std::string& inContext,
  const json& inPayload,
  const std::string& inDeviceID) {
  EnsureInitialized();

  auto& button = mButtons[inContext];
  // Settings can change while a switch is running; let it finish
  auto pending = std::move(button.pending);
  button = {.action = inAction, .context = inContext};
  button.pending = std::move(pending);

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
