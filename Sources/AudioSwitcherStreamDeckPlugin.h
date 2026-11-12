//==============================================================================
/**
@file       AudioSwitcherStreamDeckPlugin.h

@copyright  (c) 2018, Corsair Memory, Inc.
@copyright  (c) 2018-present, Fred Emmott.
      This source code is licensed under the MIT-style license found in the
LICENSE file.

**/
//==============================================================================

#pragma once

#include <AudioDevices/AudioDevices.h>
#include <StreamDeckSDK/ESDBasePlugin.h>

#include <asio.hpp>
#include <functional>
#include <map>
#include <memory>

#include "ButtonSettings.h"

using json = nlohmann::json;
using namespace FredEmmott::Audio;

/** Threading: every Stream Deck event arrives on the SDK's asio thread. OS
 * audio callbacks arrive on arbitrary COM threads and are posted to the asio
 * thread, so all members are only touched from there and need no locking.
 */
class AudioSwitcherStreamDeckPlugin : public ESDBasePlugin {
 public:
  AudioSwitcherStreamDeckPlugin();
  ~AudioSwitcherStreamDeckPlugin() override;

  void KeyUpForAction(
    const std::string& inAction,
    const std::string& inContext,
    const json& inPayload,
    const std::string& inDeviceID) override;

  void WillAppearForAction(
    const std::string& inAction,
    const std::string& inContext,
    const json& inPayload,
    const std::string& inDeviceID) override;
  void WillDisappearForAction(
    const std::string& inAction,
    const std::string& inContext,
    const json& inPayload,
    const std::string& inDeviceID) override;

  void SendToPlugin(
    const std::string& inAction,
    const std::string& inContext,
    const json& inPayload,
    const std::string& inDeviceID) override;

  void DidReceiveSettings(
    const std::string& inAction,
    const std::string& inContext,
    const json& inPayload,
    const std::string& inDeviceID) override;

  void SystemDidWakeUp() override;

 private:
  struct Button {
    std::string action;
    std::string context;
    // Everything the property inspector stored, including keys this plugin
    // does not parse (e.g. labels), so writing settings back keeps them.
    json rawSettings;
    ButtonSettings settings;
    // The endpoints currently representing the configured devices
    std::string primaryID;
    std::string secondaryID;
  };

  std::map<std::string, Button> mButtons;

  // Created on the first event, once the SDK's asio context is running
  std::shared_ptr<asio::io_context> mAsioContext;
  std::unique_ptr<asio::steady_timer> mRefreshTimer;
  DefaultChangeCallbackHandle mDefaultChangeCallback;
  AudioDevicePlugEventCallbackHandle mPlugEventCallback;

  void EnsureInitialized();
  void PostToPluginThread(std::function<void()> fun);

  void OnDefaultDeviceChanged(
    AudioDeviceDirection direction,
    AudioDeviceRole role,
    const std::string& activeAudioDeviceID);
  void ScheduleRefreshAllButtons();
  void RefreshAllButtons();

  void ApplySettings(Button& button, const json& settings);
  void ResolveDevices(Button& button, const AudioDeviceList& devices);
  void ResolveDevices(Button& button);
  void UpdateState(const Button& button, const std::string& activeDevice);
  void UpdateState(const Button& button);
};
