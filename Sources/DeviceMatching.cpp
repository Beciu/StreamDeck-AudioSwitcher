/* Copyright (c) 2018-present, Fred Emmott
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */

#include "DeviceMatching.h"

#include <regex>
#include <vector>

std::string FuzzifyInterfaceName(const std::string& name) {
  // Either the whole name ("2- Foo") or embedded ("Speakers (2- Foo)")
  static const std::regex pattern {"(^|\\()[0-9]+- "};
  return std::regex_replace(
    name, pattern, "$1", std::regex_constants::format_first_only);
}

namespace {

// Onboard audio and software devices all share the computer's own container,
// so it doesn't identify a physical device.
constexpr std::string_view COMPUTER_CONTAINER_ID
  = "{00000000-0000-0000-FFFF-FFFFFFFFFFFF}";

bool HaveSameInterface(const AudioDeviceInfo& a, const AudioDeviceInfo& b) {
  return FuzzifyInterfaceName(a.interfaceName)
    == FuzzifyInterfaceName(b.interfaceName);
}

bool HaveSameNames(const AudioDeviceInfo& a, const AudioDeviceInfo& b) {
  return a.endpointName == b.endpointName && HaveSameInterface(a, b);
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
    std::vector<std::string> sameInterface;
    for (const auto& [id, device]: devices) {
      if (
        device.state != AudioDeviceState::CONNECTED
        || device.containerID != containerID
        || !HaveSameInterface(device, known)) {
        continue;
      }
      if (device.endpointName == known.endpointName) {
        return {id, DeviceMatch::SamePhysicalDevice};
      }
      sameInterface.push_back(id);
    }
    // A renamed endpoint comes back with its factory name when Windows
    // re-creates it; within one physical device, a single candidate is it.
    if (
      sameInterface.size() == 1
      && containerID != COMPUTER_CONTAINER_ID) {
      return {sameInterface.front(), DeviceMatch::SameName};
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
