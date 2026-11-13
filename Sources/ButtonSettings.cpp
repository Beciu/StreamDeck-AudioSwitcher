/* Copyright (c) 2018-present, Fred Emmott
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */

#include "ButtonSettings.h"

#include "audio_json.h"

NLOHMANN_JSON_SERIALIZE_ENUM(
  DeviceMatchStrategy,
  {
    {DeviceMatchStrategy::ID, "ID"},
    {DeviceMatchStrategy::Fuzzy, "Fuzzy"},
  });

// The first entry is the fallback for unknown values
NLOHMANN_JSON_SERIALIZE_ENUM(
  ButtonRole,
  {
    {ButtonRole::DEFAULT, "default"},
    {ButtonRole::COMMUNICATION, "communication"},
    {ButtonRole::ALL, "all"},
  });

std::vector<AudioDeviceRole> AudioDeviceRoles(ButtonRole role) {
  switch (role) {
    case ButtonRole::COMMUNICATION:
      return {AudioDeviceRole::COMMUNICATION};
    case ButtonRole::ALL:
      return {AudioDeviceRole::DEFAULT, AudioDeviceRole::COMMUNICATION};
    case ButtonRole::DEFAULT:
    default:
      return {AudioDeviceRole::DEFAULT};
  }
}

namespace {

// Settings from old versions store the device as a bare ID string
AudioDeviceInfo DeviceFromJson(const nlohmann::json& j) {
  if (j.is_string()) {
    return {.id = j.get<std::string>()};
  }
  if (j.is_object()) {
    return j.get<AudioDeviceInfo>();
  }
  return {};
}

}// namespace

void from_json(const nlohmann::json& j, ButtonSettings& bs) {
  if (!j.contains("direction")) {
    return;
  }

  bs.direction = j.at("direction");

  if (j.contains("role")) {
    bs.role = j.at("role");
  }

  if (j.contains("primary")) {
    bs.primaryDevice = DeviceFromJson(j.at("primary"));
  }

  if (j.contains("secondary")) {
    bs.secondaryDevice = DeviceFromJson(j.at("secondary"));
  }

  if (j.contains("matchStrategy")) {
    bs.matchStrategy = j.at("matchStrategy");
  }
}

void to_json(nlohmann::json& j, const ButtonSettings& bs) {
  j = {
    {"direction", bs.direction},
    {"role", bs.role},
    {"primary", bs.primaryDevice},
    {"secondary", bs.secondaryDevice},
    {"matchStrategy", bs.matchStrategy},
  };
}
