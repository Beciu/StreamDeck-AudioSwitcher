/* Copyright (c) 2018-present, Fred Emmott
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */

// Minimal self-contained tests for ResolveDevice(); the scenarios mirror real
// endpoint lists from a system with NVIDIA HDMI/DP monitor audio.

#include <cstdlib>
#include <iostream>
#include <string>

#include "DeviceMatching.h"

namespace {

int gFailures = 0;

void Expect(
  const std::string& name,
  const ResolvedDevice& actual,
  const std::string& expectedID,
  DeviceMatch expectedMatch) {
  if (actual.id == expectedID && actual.match == expectedMatch) {
    std::cout << "PASS " << name << "\n";
    return;
  }
  ++gFailures;
  std::cout << "FAIL " << name << ": got '" << actual.id << "' (match "
            << static_cast<int>(actual.match) << "), expected '" << expectedID
            << "' (match " << static_cast<int>(expectedMatch) << ")\n";
}

constexpr auto NVIDIA = "NVIDIA High Definition Audio";
constexpr auto ASUS_CONTAINER = "{953B7E84-6008-5A06-896B-15A626346296}";
constexpr auto SAMSUNG_A_CONTAINER = "{BBAC07C4-3195-596F-8FAE-981D622B9585}";
constexpr auto SAMSUNG_B_CONTAINER = "{86994599-095E-574F-9D08-E39EA55A4FEE}";
constexpr auto PC_CONTAINER = "{00000000-0000-0000-FFFF-FFFFFFFFFFFF}";

AudioDeviceInfo Device(
  const std::string& id,
  const std::string& endpoint,
  const std::string& interfaceName,
  AudioDeviceState state,
  const std::string& container) {
  return {
    .id = id,
    .interfaceName = interfaceName,
    .endpointName = endpoint,
    .displayName = endpoint + " (" + interfaceName + ")",
    .direction = AudioDeviceDirection::OUTPUT,
    .state = state,
    .containerID = container,
  };
}

constexpr auto CONNECTED = AudioDeviceState::CONNECTED;
constexpr auto NOT_PRESENT = AudioDeviceState::DEVICE_NOT_PRESENT;

AudioDeviceList List(std::initializer_list<AudioDeviceInfo> devices) {
  AudioDeviceList out;
  for (const auto& device: devices) {
    out[device.id] = device;
  }
  return out;
}

// After a reboot the ASUS monitor landed on a different NVIDIA pin, and the
// two identical Samsung monitors are both connected.
const auto MOVED_MONITORS = List({
  Device("asus-pin0", "ASUS VG249", NVIDIA, NOT_PRESENT, ASUS_CONTAINER),
  Device("asus-pin2", "ASUS VG249", NVIDIA, CONNECTED, ASUS_CONTAINER),
  Device("samsung-a-pin1", "C24F390", NVIDIA, NOT_PRESENT, SAMSUNG_A_CONTAINER),
  Device("samsung-a-pin0", "C24F390", NVIDIA, CONNECTED, SAMSUNG_A_CONTAINER),
  Device("samsung-b-pin3", "C24F390", NVIDIA, CONNECTED, SAMSUNG_B_CONTAINER),
  Device("realtek", "Speakers", "Realtek(R) Audio", NOT_PRESENT, PC_CONTAINER),
  Device("steam", "Speakers", "Steam Streaming Speakers", CONNECTED, PC_CONTAINER),
});

}// namespace

int main() {
  const auto& devices = MOVED_MONITORS;

  Expect(
    "empty saved device",
    ResolveDevice({}, DeviceMatchStrategy::ID, devices),
    "",
    DeviceMatch::None);

  Expect(
    "connected saved ID is used as-is",
    ResolveDevice(devices.at("asus-pin2"), DeviceMatchStrategy::ID, devices),
    "asus-pin2",
    DeviceMatch::SavedID);

  Expect(
    "moved monitor is found by container, even in exact mode",
    ResolveDevice(devices.at("asus-pin0"), DeviceMatchStrategy::ID, devices),
    "asus-pin2",
    DeviceMatch::SamePhysicalDevice);

  Expect(
    "old settings with only an ID use the OS's info for that ID",
    ResolveDevice({.id = "asus-pin0"}, DeviceMatchStrategy::ID, devices),
    "asus-pin2",
    DeviceMatch::SamePhysicalDevice);

  // The name-only fuzzy match would pick samsung-a-pin0 or samsung-b-pin3,
  // whichever sorts first; the container identifies the right one.
  for (const auto strategy: {DeviceMatchStrategy::ID, DeviceMatchStrategy::Fuzzy}) {
    Expect(
      "identical twin monitor is told apart by container",
      ResolveDevice(devices.at("samsung-a-pin1"), strategy, devices),
      "samsung-a-pin0",
      DeviceMatch::SamePhysicalDevice);
  }

  Expect(
    "same container but different interface does not match",
    ResolveDevice(devices.at("realtek"), DeviceMatchStrategy::Fuzzy, devices),
    "realtek",
    DeviceMatch::SavedID);

  auto unknownASUS
    = Device("asus-gone", "ASUS VG249", NVIDIA, CONNECTED, "{AAAAAAAA-0000-0000-0000-000000000000}");
  Expect(
    "exact mode keeps a missing ID when the container differs",
    ResolveDevice(unknownASUS, DeviceMatchStrategy::ID, devices),
    "asus-gone",
    DeviceMatch::SavedID);
  Expect(
    "fuzzy mode falls back to names when the container differs",
    ResolveDevice(unknownASUS, DeviceMatchStrategy::Fuzzy, devices),
    "asus-pin2",
    DeviceMatch::SameName);

  auto numberedUSB = List({
    Device("usb-new", "Speakers", "2- USB Audio", CONNECTED, "{C0000000-0000-0000-0000-000000000001}"),
  });
  Expect(
    "fuzzy mode ignores Windows' 'N- ' interface prefix",
    ResolveDevice(
      Device("usb-old", "Speakers", "USB Audio", NOT_PRESENT, ""),
      DeviceMatchStrategy::Fuzzy,
      numberedUSB),
    "usb-new",
    DeviceMatch::SameName);

  const auto renamed = List({
    Device("monitor-old", "Living room TV", NVIDIA, NOT_PRESENT, ASUS_CONTAINER),
    Device("monitor-new", "ASUS VG249", NVIDIA, CONNECTED, ASUS_CONTAINER),
    Device("speakers-old", "Desk", "Realtek(R) Audio", NOT_PRESENT, PC_CONTAINER),
    Device("spdif", "Realtek Digital Output", "Realtek(R) Audio", CONNECTED, PC_CONTAINER),
  });
  Expect(
    "renamed endpoint: the device's only endpoint on that interface is used",
    ResolveDevice(renamed.at("monitor-old"), DeviceMatchStrategy::ID, renamed),
    "monitor-new",
    DeviceMatch::SameName);
  Expect(
    "renamed endpoint: not for onboard audio sharing the computer container",
    ResolveDevice(renamed.at("speakers-old"), DeviceMatchStrategy::ID, renamed),
    "speakers-old",
    DeviceMatch::SavedID);

  if (FuzzifyInterfaceName("Speakers (2- USB Audio)") != "Speakers (USB Audio)") {
    ++gFailures;
    std::cout << "FAIL embedded number prefix is stripped\n";
  } else {
    std::cout << "PASS embedded number prefix is stripped\n";
  }

  Expect(
    "saved state is ignored for IDs the OS no longer knows",
    ResolveDevice(
      Device("usb-old", "Speakers", "USB Audio", CONNECTED, ""),
      DeviceMatchStrategy::ID,
      numberedUSB),
    "usb-old",
    DeviceMatch::SavedID);

  std::cout << (gFailures ? "FAILED\n" : "ALL PASSED\n");
  return gFailures ? EXIT_FAILURE : EXIT_SUCCESS;
}
