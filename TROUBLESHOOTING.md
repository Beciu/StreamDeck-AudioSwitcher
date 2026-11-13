# Troubleshooting

## No property page, or does not work

1. 32-bit Windows is not supported.
2. If you can see the property page, open the device list; if your device is listed multiple times, you usually want the first one, but try every entry.
3. Try fully quitting the StreamDeck software and re-opening it. To fully quit, right click on the system tray icon, and select "Quit Stream Deck".
4. Check your anti-virus or other anti-malware history to make sure it has not modified it.
5. Try removing the action/icon and re-adding it.
6. Try uninstalling and re-installing the plugin. If this fixes the issue, check your anti-virus/anti-malware software again.

## Why devices get "lost" after a reboot

Windows identifies audio devices by endpoint IDs, and creates a new endpoint ID whenever the same device shows up on a different port. This is common with HDMI/DisplayPort monitor audio: the GPU exposes one audio "pin" per video output, and which pin a monitor is assigned to can change after a reboot, waking from sleep, or a driver update. The old endpoint stays around as "not present".

Since 3.3, the plugin also remembers the Windows *container ID* of each device, which is stable per physical device. When the saved endpoint is not connected, the plugin looks for a connected endpoint of the same physical device (same container ID and names), switches to it, and updates the button's saved settings. This works in both matching modes, and also tells apart identical devices, such as two monitors of the same model. The button's state also refreshes when devices are added or removed, or the system wakes from sleep.

## The key shows dots while switching

A key only changes its image once the switch is confirmed: Windows reports the new default device, and audio has actually moved - it plays on the new device, or the old device went quiet. Until then the title shows animated dots. After 10 seconds the key shows whatever Windows reports, with an alert if the default device did not change.

Each key press is logged with timings to `%APPDATA%\Elgato\StreamDeck\logs\com.fredemmott.audiooutputswitch0.log`, e.g.:

```
Key pressed: active 'Headset Earphone (...)', target 'ASUS VG249 (...)'
Switched to 'ASUS VG249 (...)' in 420ms: Windows call 35ms, default reported after 100ms, audio playing on new device
```

## Device matching modes

- **Exact**: use the saved device, or a different endpoint of the same physical device.
- **Fuzzy**: as above; if that fails, also accept any connected device with the same name. A name match is not saved, as it could be a different device of the same model.

## Devices are listed multiple times in the properties page

The same physical device may be considered a different device by Windows/MacOS, e.g. if plugged into a different USB port. The list shows all currently present devices, and the configured device even if it is not currently present.

Separate devices of the same model, such as two identical monitors, are also listed with the same name.
