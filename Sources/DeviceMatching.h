/* Copyright (c) 2018-present, Fred Emmott
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */
#pragma once

#include <AudioDevices/AudioDevices.h>

#include <map>
#include <string>

using namespace FredEmmott::Audio;

enum class DeviceMatchStrategy {
  ID,
  Fuzzy,
};

using AudioDeviceList = std::map<std::string, AudioDeviceInfo>;

// Windows likes to replace "Foo" with "2- Foo", also inside "Bar (2- Foo)"
std::string FuzzifyInterfaceName(const std::string& name);

/** Find the endpoint that currently represents `saved`.
 *
 * Windows creates a new endpoint ID whenever a device shows up on a different
 * port - e.g. a monitor that NVIDIA assigns to a different HDMI/DP audio pin
 * after a reboot, wake from sleep, or driver update. The old ID then stays
 * around as "not present".
 *
 * Order:
 * 1. the saved ID, if it is connected
 * 2. (any strategy) a connected endpoint of the same physical device: same
 *    container ID, endpoint name, and interface name. This can tell apart two
 *    identical monitors, which name matching cannot.
 *    If no name matches but the physical device has exactly one connected
 *    endpoint on the same interface, that one (a renamed endpoint that
 *    Windows re-created with its factory name). Not for onboard audio,
 *    which shares the computer's container.
 * 3. (Fuzzy only) a connected endpoint with the same names
 * 4. the saved ID, even though it is not connected
 *
 * `devices` must contain all endpoints for the direction, including
 * disconnected ones: Windows keeps their properties, which lets settings saved
 * by older versions (without a container ID) be matched too.
 */
enum class DeviceMatch {
  None,// no saved device
  SavedID,// the saved ID; check its state before using it
  SamePhysicalDevice,// safe to persist as the new saved device
  SameName,// a guess; do not persist, could be an identical twin device
};

struct ResolvedDevice {
  std::string id;
  DeviceMatch match = DeviceMatch::None;
};

ResolvedDevice ResolveDevice(
  const AudioDeviceInfo& saved,
  DeviceMatchStrategy strategy,
  const AudioDeviceList& devices);
