/* Copyright (c) 2019-present, Fred Emmott
 *
 * This source code is licensed under the MIT-style license found in the
 * LICENSE file.
 */

#include <AudioDevices/AudioDevices.h>

// Include order matters for these; don't let the autoformatter break things
// clang-format off
#include <Windows.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <Unknwn.h>
// clang-format on

#include <winrt/base.h>

#include <mutex>

#include "Functiondiscoverykeys_devpkey.h"
#include "PolicyConfig.h"

#pragma comment(lib, "WindowsApp.lib")

namespace FredEmmott::Audio {

namespace {

std::string Utf16ToUtf8(const std::wstring& utf16) {
  if (utf16.empty()) {
    return std::string();
  }
  return winrt::to_string(utf16);
}

std::wstring Utf8ToUtf16(const std::string& utf8) {
  if (utf8.empty()) {
    return std::wstring();
  }
  return std::wstring(winrt::to_hstring(utf8));
}

EDataFlow AudioDeviceDirectionToEDataFlow(const AudioDeviceDirection dir) {
  switch (dir) {
    case AudioDeviceDirection::INPUT:
      return eCapture;
    case AudioDeviceDirection::OUTPUT:
      return eRender;
  }
  __assume(0);
}

ERole AudioDeviceRoleToERole(const AudioDeviceRole role) {
  switch (role) {
    case AudioDeviceRole::COMMUNICATION:
      return eCommunications;
    case AudioDeviceRole::DEFAULT:
      return eConsole;
  }
  __assume(0);
}

// Owns a PROPVARIANT and clears it on scope exit; without this every
// enumeration leaked the strings returned by IPropertyStore::GetValue.
class ScopedPropVariant {
 public:
  ScopedPropVariant() {
    PropVariantInit(&mValue);
  }
  ~ScopedPropVariant() {
    PropVariantClear(&mValue);
  }
  ScopedPropVariant(const ScopedPropVariant&) = delete;
  ScopedPropVariant& operator=(const ScopedPropVariant&) = delete;

  PROPVARIANT* put() {
    PropVariantClear(&mValue);
    return &mValue;
  }

  std::string ToUtf8String() const {
    if (mValue.vt != VT_LPWSTR || !mValue.pwszVal) {
      return {};
    }
    return Utf16ToUtf8(mValue.pwszVal);
  }

  std::string ToGuidString() const {
    if (mValue.vt != VT_CLSID || !mValue.puuid) {
      return {};
    }
    wchar_t buffer[39] {};
    if (StringFromGUID2(*mValue.puuid, buffer, std::size(buffer)) == 0) {
      return {};
    }
    return Utf16ToUtf8(buffer);
  }

 private:
  PROPVARIANT mValue;
};

std::string GetDeviceID(IMMDevice* device) {
  LPWSTR nativeID = nullptr;
  if (FAILED(device->GetId(&nativeID)) || !nativeID) {
    return {};
  }
  const auto id = Utf16ToUtf8(nativeID);
  CoTaskMemFree(nativeID);
  return id;
}

// Not cached: devices come and go (e.g. monitors moving between GPU audio
// pins), GetDevice() is cheap, and a static cache is not thread-safe.
result<winrt::com_ptr<IMMDevice>> DeviceIDToDevice(
  const std::string& device_id) {
  auto de
    = winrt::create_instance<IMMDeviceEnumerator>(__uuidof(MMDeviceEnumerator));
  auto utf16 = Utf8ToUtf16(device_id);
  winrt::com_ptr<IMMDevice> device;
  de->GetDevice(utf16.c_str(), device.put());
  if (!device) {
    return {unexpect, Error::DEVICE_NOT_AVAILABLE};
  }
  return device;
}

result<winrt::com_ptr<IAudioEndpointVolume>> DeviceIDToAudioEndpointVolume(
  const std::string& device_id) {
  static std::mutex cacheMutex;
  std::scoped_lock lock(cacheMutex);
  static std::map<std::string, winrt::com_ptr<IAudioEndpointVolume>> cache;
  const auto cached = cache.find(device_id);
  if (cached != cache.end()) {
    return cached->second;
  }
  auto device = DeviceIDToDevice(device_id);
  if (!device) {
    return {unexpect, device.error()};
  }
  winrt::com_ptr<IAudioEndpointVolume> volume;
  (*device)->Activate(
    __uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, volume.put_void());
  if (!volume) {
    return {unexpect, Error::OPERATION_UNSUPPORTED};
  }
  cache[device_id] = volume;
  return volume;
}

AudioDeviceState GetAudioDeviceState(const winrt::com_ptr<IMMDevice>& device) {
  if (!device) {
    return AudioDeviceState::DEVICE_NOT_PRESENT;
  }

  DWORD nativeState;
  if (device->GetState(&nativeState) != S_OK) {
    return AudioDeviceState::DEVICE_NOT_PRESENT;
  }

  switch (nativeState) {
    case DEVICE_STATE_ACTIVE:
      return AudioDeviceState::CONNECTED;
    case DEVICE_STATE_DISABLED:
      return AudioDeviceState::DEVICE_DISABLED;
    case DEVICE_STATE_NOTPRESENT:
      return AudioDeviceState::DEVICE_NOT_PRESENT;
    case DEVICE_STATE_UNPLUGGED:
      return AudioDeviceState::DEVICE_PRESENT_NO_CONNECTION;
  }

  __assume(0);
}

}// namespace

AudioDeviceState GetAudioDeviceState(const std::string& id) {
  auto device = DeviceIDToDevice(id);
  if (!device.has_value()) {
    return AudioDeviceState::DEVICE_NOT_PRESENT;
  }
  return GetAudioDeviceState(*device);
}

std::map<std::string, AudioDeviceInfo> GetAudioDeviceList(
  AudioDeviceDirection direction) {
  auto de
    = winrt::create_instance<IMMDeviceEnumerator>(__uuidof(MMDeviceEnumerator));

  winrt::com_ptr<IMMDeviceCollection> devices;
  de->EnumAudioEndpoints(
    AudioDeviceDirectionToEDataFlow(direction),
    DEVICE_STATEMASK_ALL,
    devices.put());

  UINT deviceCount;
  devices->GetCount(&deviceCount);
  std::map<std::string, AudioDeviceInfo> out;

  for (UINT i = 0; i < deviceCount; ++i) {
    winrt::com_ptr<IMMDevice> device;
    devices->Item(i, device.put());
    if (!device) {
      continue;
    }
    const auto id = GetDeviceID(device.get());
    if (id.empty()) {
      continue;
    }
    winrt::com_ptr<IPropertyStore> properties;
    device->OpenPropertyStore(STGM_READ, properties.put());
    if (!properties) {
      continue;
    }
    ScopedPropVariant combinedName;
    properties->GetValue(PKEY_Device_FriendlyName, combinedName.put());
    ScopedPropVariant interfaceName;
    properties->GetValue(PKEY_DeviceInterface_FriendlyName, interfaceName.put());
    ScopedPropVariant endpointName;
    properties->GetValue(PKEY_Device_DeviceDesc, endpointName.put());
    ScopedPropVariant containerID;
    properties->GetValue(PKEY_Device_ContainerId, containerID.put());

    auto displayName = combinedName.ToUtf8String();
    if (displayName.empty()) {
      continue;
    }

    out[id] = AudioDeviceInfo {
      .id = id,
      .interfaceName = interfaceName.ToUtf8String(),
      .endpointName = endpointName.ToUtf8String(),
      .displayName = std::move(displayName),
      .direction = direction,
      .state = GetAudioDeviceState(device),
      .containerID = containerID.ToGuidString(),
    };
  }
  return out;
}

std::string GetDefaultAudioDeviceID(
  AudioDeviceDirection direction,
  AudioDeviceRole role) {
  auto de
    = winrt::create_instance<IMMDeviceEnumerator>(__uuidof(MMDeviceEnumerator));
  if (!de) {
    return std::string();
  }
  winrt::com_ptr<IMMDevice> device;
  de->GetDefaultAudioEndpoint(
    AudioDeviceDirectionToEDataFlow(direction),
    AudioDeviceRoleToERole(role),
    device.put());
  if (!device) {
    return std::string();
  }
  return GetDeviceID(device.get());
}

void SetDefaultAudioDeviceID(
  AudioDeviceDirection direction,
  AudioDeviceRole role,
  const std::string& desiredID) {
  if (desiredID == GetDefaultAudioDeviceID(direction, role)) {
    return;
  }

  const auto utf16 = Utf8ToUtf16(desiredID);
  const auto setDefault = [&](auto& policyConfig) {
    policyConfig->SetDefaultEndpoint(
      utf16.c_str(), AudioDeviceRoleToERole(role));
    if (role == AudioDeviceRole::DEFAULT) {
      // Match the Windows sound settings, which set both console and
      // multimedia; otherwise apps that follow eMultimedia keep playing on the
      // old device.
      policyConfig->SetDefaultEndpoint(utf16.c_str(), eMultimedia);
    }
  };

  // IPolicyConfig (Windows 7+) is what EarTrumpet, SoundSwitch etc. use; the
  // Vista interface is still present, so keep it as a fallback.
  winrt::com_ptr<IPolicyConfig> policyConfig;
  if (SUCCEEDED(CoCreateInstance(
        __uuidof(CPolicyConfigClient),
        nullptr,
        CLSCTX_ALL,
        __uuidof(IPolicyConfig),
        policyConfig.put_void()))) {
    setDefault(policyConfig);
    return;
  }
  winrt::com_ptr<IPolicyConfigVista> vistaPolicyConfig;
  if (SUCCEEDED(CoCreateInstance(
        __uuidof(CPolicyConfigVistaClient),
        nullptr,
        CLSCTX_ALL,
        __uuidof(IPolicyConfigVista),
        vistaPolicyConfig.put_void()))) {
    setDefault(vistaPolicyConfig);
  }
}

result<float> GetAudioDevicePeak(const std::string& deviceID) {
  auto device = DeviceIDToDevice(deviceID);
  if (!device) {
    return {unexpect, device.error()};
  }
  winrt::com_ptr<IAudioMeterInformation> meter;
  (*device)->Activate(
    __uuidof(IAudioMeterInformation), CLSCTX_ALL, nullptr, meter.put_void());
  if (!meter) {
    return {unexpect, Error::OPERATION_UNSUPPORTED};
  }
  float peak = 0;
  if (FAILED(meter->GetPeakValue(&peak))) {
    return {unexpect, Error::UNKNOWN};
  }
  return peak;
}

result<bool> IsAudioDeviceMuted(const std::string& deviceID) {
  auto volume = DeviceIDToAudioEndpointVolume(deviceID);
  if (!volume) {
    return {unexpect, volume.error()};
  }

  BOOL ret;
  (*volume)->GetMute(&ret);
  return ret;
}

result<void> MuteAudioDevice(const std::string& deviceID) {
  auto volume = DeviceIDToAudioEndpointVolume(deviceID);
  if (!volume) {
    return {unexpect, volume.error()};
  }
  (*volume)->SetMute(true, nullptr);
  return {};
}

result<void> UnmuteAudioDevice(const std::string& deviceID) {
  auto volume = DeviceIDToAudioEndpointVolume(deviceID);
  if (!volume) {
    return {unexpect, volume.error()};
  }
  (*volume)->SetMute(false, nullptr);
  return {};
}

result<VolumeRange> GetDeviceVolumeRange(const std::string& deviceID) {
  auto volume = DeviceIDToAudioEndpointVolume(deviceID);
  if (!volume) {
    return {unexpect, volume.error()};
  }

  VolumeRange ret {};
  UINT currentStep;
  UINT stepCount;
  (*volume)->GetVolumeRange(
    &ret.minDecibels, &ret.maxDecibels, &ret.incrementDecibels);
  (*volume)->GetVolumeStepInfo(&currentStep, &stepCount);

  ret.volumeSteps = stepCount;
  return ret;
}

result<Volume> GetDeviceVolume(const std::string& deviceID) {
  auto volume = DeviceIDToAudioEndpointVolume(deviceID);
  if (!volume) {
    return {unexpect, volume.error()};
  }

  BOOL muted;
  UINT currentStep;
  UINT stepCount;
  FLOAT volumeDecibels;
  FLOAT volumeScalar;
  (*volume)->GetMute(&muted);
  (*volume)->GetVolumeStepInfo(&currentStep, &stepCount);
  (*volume)->GetMasterVolumeLevel(&volumeDecibels);
  (*volume)->GetMasterVolumeLevelScalar(&volumeScalar);

  Volume ret {
    .isMuted = static_cast<bool>(muted),
    .volumeScalar = volumeScalar,
    .volumeDecibels = volumeDecibels,
    .volumeStep = currentStep,
  };

  return ret;
}

result<void> SetDeviceVolumeScalar(const std::string& deviceID, float value) {
  const auto aev = DeviceIDToAudioEndpointVolume(deviceID);
  if (!aev) {
    return {unexpect, aev.error()};
  }

  if ((*aev)->SetMasterVolumeLevelScalar(value, nullptr) == E_INVALIDARG) {
    return {unexpect, Error::OUT_OF_RANGE};
  }

  return {};
}

result<void> SetDeviceVolumeDecibels(const std::string& deviceID, float value) {
  const auto aev = DeviceIDToAudioEndpointVolume(deviceID);
  if (!aev) {
    return {unexpect, aev.error()};
  }

  if ((*aev)->SetMasterVolumeLevel(value, nullptr) == E_INVALIDARG) {
    return {unexpect, Error::OUT_OF_RANGE};
  }

  return {};
}

result<void> IncreaseDeviceVolume(const std::string& deviceID) {
  const auto aev = DeviceIDToAudioEndpointVolume(deviceID);
  if (!aev) {
    return {unexpect, aev.error()};
  }

  (*aev)->VolumeStepUp(nullptr);

  return {};
}

result<void> DecreaseDeviceVolume(const std::string& deviceID) {
  const auto aev = DeviceIDToAudioEndpointVolume(deviceID);
  if (!aev) {
    return {unexpect, aev.error()};
  }

  (*aev)->VolumeStepDown(nullptr);

  return {};
}

namespace {
class VolumeCOMCallback
  : public winrt::implements<VolumeCOMCallback, IAudioEndpointVolumeCallback> {
 public:
  VolumeCOMCallback(std::function<void(PAUDIO_VOLUME_NOTIFICATION_DATA)> cb)
    : mCB(cb) {
  }

  ~VolumeCOMCallback() {
  }

  virtual HRESULT OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA pNotify) override {
    mCB(pNotify);
    return S_OK;
  }

 private:
  std::function<void(PAUDIO_VOLUME_NOTIFICATION_DATA)> mCB;
};

}// namespace

class MuteCallbackHandle::Impl {
 public:
  winrt::com_ptr<IAudioEndpointVolumeCallback> impl;
  winrt::com_ptr<IAudioEndpointVolume> dev;
  ~Impl() {
    dev->UnregisterControlChangeNotify(impl.get());
  }
};

MuteCallbackHandle::MuteCallbackHandle(const std::shared_ptr<Impl>& p) : p(p) {
}

MuteCallbackHandle::~MuteCallbackHandle() = default;

result<MuteCallbackHandle> AddAudioDeviceMuteUnmuteCallback(
  const std::string& deviceID,
  std::function<void(bool isMuted)> cb) {
  auto dev = DeviceIDToAudioEndpointVolume(deviceID);
  if (!dev.has_value()) {
    return {unexpect, dev.error()};
  }

  auto impl = winrt::make<VolumeCOMCallback>(
    [cb](PAUDIO_VOLUME_NOTIFICATION_DATA data) { cb(data->bMuted); });
  auto ret = (*dev)->RegisterControlChangeNotify(impl.get());
  if (ret != S_OK) {
    return {unexpect, Error::OPERATION_UNSUPPORTED};
  }

  return {{std::make_shared<MuteCallbackHandle::Impl>(impl, *dev)}};
}

class VolumeCallbackHandle::Impl {
 public:
  winrt::com_ptr<IAudioEndpointVolumeCallback> impl;
  winrt::com_ptr<IAudioEndpointVolume> dev;
  ~Impl() {
    dev->UnregisterControlChangeNotify(impl.get());
  }
};

VolumeCallbackHandle::VolumeCallbackHandle(const std::shared_ptr<Impl>& p)
  : p(p) {
}

VolumeCallbackHandle::~VolumeCallbackHandle() = default;

result<VolumeCallbackHandle> AddAudioDeviceVolumeCallback(
  const std::string& deviceID,
  std::function<void(const Volume&)> cb) {
  auto dev = DeviceIDToAudioEndpointVolume(deviceID);
  if (!dev.has_value()) {
    return {unexpect, dev.error()};
  }

  auto impl = winrt::make<VolumeCOMCallback>(
    [cb, deviceID](PAUDIO_VOLUME_NOTIFICATION_DATA data) {
      auto volume = GetDeviceVolume(deviceID).value();
      volume.isMuted = data->bMuted;
      volume.volumeScalar = data->fMasterVolume;
      cb(volume);
    });
  auto ret = (*dev)->RegisterControlChangeNotify(impl.get());
  if (ret != S_OK) {
    return {unexpect, Error::OPERATION_UNSUPPORTED};
  }

  return {{std::make_shared<VolumeCallbackHandle::Impl>(impl, *dev)}};
}

namespace {
typedef std::function<
  void(AudioDeviceDirection, AudioDeviceRole, const std::string&)>
  DefaultChangeCallbackFun;
class DefaultChangeCOMCallback
  : public winrt::implements<DefaultChangeCOMCallback, IMMNotificationClient> {
 public:
  DefaultChangeCOMCallback(DefaultChangeCallbackFun cb) : mCB(cb) {
  }

  virtual HRESULT OnDefaultDeviceChanged(
    EDataFlow flow,
    ERole winAudioDeviceRole,
    LPCWSTR defaultDeviceID) override {
    AudioDeviceRole role;
    switch (winAudioDeviceRole) {
      case ERole::eMultimedia:
        return S_OK;
      case ERole::eCommunications:
        role = AudioDeviceRole::COMMUNICATION;
        break;
      case ERole::eConsole:
        role = AudioDeviceRole::DEFAULT;
        break;
    }
    const AudioDeviceDirection direction = (flow == EDataFlow::eCapture)
      ? AudioDeviceDirection::INPUT
      : AudioDeviceDirection::OUTPUT;
    // NULL when the role has no default device left (e.g. last one removed)
    mCB(
      direction,
      role,
      defaultDeviceID ? Utf16ToUtf8(defaultDeviceID) : std::string {});

    return S_OK;
  };

  virtual HRESULT OnDeviceAdded(LPCWSTR pwstrDeviceId) override {
    return S_OK;
  };

  virtual HRESULT OnDeviceRemoved(LPCWSTR pwstrDeviceId) override {
    return S_OK;
  };

  virtual HRESULT OnDeviceStateChanged(LPCWSTR pwstrDeviceId, DWORD dwNewState)
    override {
    return S_OK;
  };

  virtual HRESULT OnPropertyValueChanged(
    LPCWSTR pwstrDeviceId,
    const PROPERTYKEY key) override {
    return S_OK;
  };

 private:
  DefaultChangeCallbackFun mCB;
};

}// namespace

struct DefaultChangeCallbackHandle::Impl {
  winrt::com_ptr<IMMNotificationClient> impl;
  winrt::com_ptr<IMMDeviceEnumerator> enumerator;
  ~Impl() {
    enumerator->UnregisterEndpointNotificationCallback(impl.get());
  }
};

DefaultChangeCallbackHandle::DefaultChangeCallbackHandle(
  const std::shared_ptr<Impl>& p)
  : p(p) {
}

DefaultChangeCallbackHandle::~DefaultChangeCallbackHandle() = default;

DefaultChangeCallbackHandle AddDefaultAudioDeviceChangeCallback(
  DefaultChangeCallbackFun cb) {
  auto de
    = winrt::create_instance<IMMDeviceEnumerator>(__uuidof(MMDeviceEnumerator));
  if (!de) {
    return {};
  }
  auto impl = winrt::make<DefaultChangeCOMCallback>(cb);
  if (de->RegisterEndpointNotificationCallback(impl.get()) != S_OK) {
    return {};
  }

  return std::make_shared<DefaultChangeCallbackHandle::Impl>(impl, de);
}

namespace {
typedef std::function<void(AudioDevicePlugEvent, const std::string&)>
  AudioDevicePlugEventCallback;
class AudioDevicePlugEventCOMCallback
  : public winrt::
      implements<AudioDevicePlugEventCOMCallback, IMMNotificationClient> {
 public:
  AudioDevicePlugEventCOMCallback(AudioDevicePlugEventCallback cb) : mCB(cb) {
  }

  virtual HRESULT OnDefaultDeviceChanged(
    EDataFlow flow,
    ERole winAudioDeviceRole,
    LPCWSTR defaultDeviceID) override {
    return S_OK;
  };

  virtual HRESULT OnDeviceAdded(LPCWSTR pwstrDeviceId) override {
    mCB(AudioDevicePlugEvent::ADDED, Utf16ToUtf8(pwstrDeviceId));
    return S_OK;
  };

  virtual HRESULT OnDeviceRemoved(LPCWSTR pwstrDeviceId) override {
    mCB(AudioDevicePlugEvent::REMOVED, Utf16ToUtf8(pwstrDeviceId));
    return S_OK;
  };

  virtual HRESULT OnDeviceStateChanged(LPCWSTR pwstrDeviceId, DWORD dwNewState)
    override {
    if (dwNewState == DEVICE_STATE_ACTIVE) {
      mCB(AudioDevicePlugEvent::ADDED, Utf16ToUtf8(pwstrDeviceId));
    } else {
      mCB(AudioDevicePlugEvent::REMOVED, Utf16ToUtf8(pwstrDeviceId));
    }
    return S_OK;
  };

  virtual HRESULT OnPropertyValueChanged(
    LPCWSTR pwstrDeviceId,
    const PROPERTYKEY key) override {
    return S_OK;
  };

 private:
  AudioDevicePlugEventCallback mCB;
};
}// namespace

class AudioDevicePlugEventCallbackHandle::Impl {
 public:
  winrt::com_ptr<IMMDeviceEnumerator> de;
  winrt::com_ptr<IMMNotificationClient> callback;

  ~Impl() {
    de->UnregisterEndpointNotificationCallback(callback.get());
  }
};

AudioDevicePlugEventCallbackHandle::AudioDevicePlugEventCallbackHandle(
  const std::shared_ptr<Impl>& p)
  : p(p) {
}

AudioDevicePlugEventCallbackHandle::~AudioDevicePlugEventCallbackHandle()
  = default;

AudioDevicePlugEventCallbackHandle AddAudioDevicePlugEventCallback(
  std::function<void(AudioDevicePlugEvent, const std::string&)> cb) {
  auto de
    = winrt::create_instance<IMMDeviceEnumerator>(__uuidof(MMDeviceEnumerator));
  auto comcb = winrt::make<AudioDevicePlugEventCOMCallback>(cb);
  de->RegisterEndpointNotificationCallback(comcb.get());
  return std::make_shared<AudioDevicePlugEventCallbackHandle::Impl>(de, comcb);
}

}// namespace FredEmmott::Audio
