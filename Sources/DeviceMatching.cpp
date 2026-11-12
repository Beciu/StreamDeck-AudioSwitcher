/* Copyright (c) 2018-present, Fred Emmott
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */

#include "DeviceMatching.h"

#include <regex>

std::string FuzzifyInterfaceName(const std::string& name) {
  static const std::regex pattern {"^([0-9]+- )?(.+)$"};
  std::smatch captures;
  if (!std::regex_match(name, captures, pattern)) {
    return name;
  }
  return captures[2];
}

namespace {

bool HaveSameNames(const AudioDeviceInfo& a, const AudioDeviceInfo& b) {
  return a.endpointName == b.endpointName
    && FuzzifyInterfaceName(a.interfaceName)
    == FuzzifyInterfaceName(b.interfaceName);
}

}// namespace

ResolvedDevice ResolveDevice(
  const AudioDeviceInfo& saved,
  DeviceMatchStrategy strategy,
  const AudioDeviceList& devices) {
  if (saved.id.empty()) {
    return {};
  }
  const ResolvedDevice savedID {saved.id, DeviceMatch::SavedID};

  // Prefer what the OS currently knows about the saved ID: settings from older
  // versions have no container ID, and names may have been updated.
  const auto it = devices.find(saved.id);
  if (it != devices.end() && it->second.state == AudioDeviceState::CONNECTED) {
    return savedID;
  }
  const auto& known = (it != devices.end()) ? it->second : saved;
  const auto& containerID
    = known.containerID.empty() ? saved.containerID : known.containerID;

  if (!containerID.empty()) {
    for (const auto& [id, device]: devices) {
      if (
        device.state == AudioDeviceState::CONNECTED
        && device.containerID == containerID && HaveSameNames(device, known)) {
        return {id, DeviceMatch::SamePhysicalDevice};
      }
    }
  }

  if (strategy == DeviceMatchStrategy::Fuzzy) {
    for (const auto& [id, device]: devices) {
      if (
        device.state == AudioDeviceState::CONNECTED
        && HaveSameNames(device, known)) {
        return {id, DeviceMatch::SameName};
      }
    }
  }

  return savedID;
}
