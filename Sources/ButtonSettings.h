/* Copyright (c) 2018-present, Fred Emmott
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */
#pragma once

#include <AudioDevices/AudioDevices.h>

#include <nlohmann/json.hpp>
#include <vector>

#include "DeviceMatching.h"

using namespace FredEmmott::Audio;

// Which Windows default(s) a button sets. ALL sets both the default and the
// communication device, so apps using either follow the switch.
enum class ButtonRole {
  DEFAULT,
  COMMUNICATION,
  ALL,
};

std::vector<AudioDeviceRole> AudioDeviceRoles(ButtonRole);

struct ButtonSettings {
  AudioDeviceDirection direction = AudioDeviceDirection::INPUT;
  ButtonRole role = ButtonRole::DEFAULT;
  AudioDeviceInfo primaryDevice;
  AudioDeviceInfo secondaryDevice;
  DeviceMatchStrategy matchStrategy = DeviceMatchStrategy::ID;
};

void from_json(const nlohmann::json&, ButtonSettings&);
void to_json(nlohmann::json&, const ButtonSettings&);
