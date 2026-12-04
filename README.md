## About this fork

The original repository is archived. This fork is version **3.3.0**: upstream v3.2.1 plus

- **Linux support** for [OpenDeck](https://github.com/nekename/OpenDeck), driving PipeWire through `pactl`. It is a stdlib-only Python script (`sdPlugin/sdaudioswitch-linux.py`) that implements both actions and talks to the unchanged property inspector, so button settings are the same on every platform. Already playing streams are moved to the new device, and the button state follows the real default device.
- **Double-press fix**: both actions declare `DisableAutomaticStates`. The plugin sets its own state, so the host advancing it as well left the button one press out of sync.
- The property inspector connects to `ws://127.0.0.1` instead of `localhost`, because OpenDeck's socket is IPv4 only. The Windows-only "Role" option is hidden on Linux.
- **Icons** from Font Awesome Free (CC BY 4.0) instead of the proprietary upstream images; see [License](#license).

**Tested on Windows 11 and on Arch Linux with PipeWire, with no problems found.** That testing used the upstream icons; the icon swap changes image files only. The Windows and macOS binaries in the release are the unchanged upstream v3.2.1 builds.

### Linux install

Needs `python3` and `pactl` (Arch: `sudo pacman -S --needed python libpulse pipewire-pulse`).

1. OpenDeck, Plugins, install from file, pick the `.streamDeckPlugin` from this fork's releases.
2. Run `./install-linux.sh` inside the installed plugin folder (usually `~/.config/opendeck/plugins/com.fredemmott.audiooutputswitch.sdPlugin`). The archive cannot carry the Unix executable bit, and without it OpenDeck fails to start the script silently.

Buttons placed before the double-press fix keep the old behaviour: remove and re-add them.

## Description

StreamDeck-AudioSwitch is a C++ plugin for the Elgato StreamDeck for setting the default audio device.

It supports:
- setting input or output device
- setting default device or communication device
- either one-button-per-device, or one button to toggle between two devices

For example, this can be useful to switch between headphones and speakers if they are on different sound cards (e.g. USB speakers or USB headphones).

# Video Demo

[![YouTube Demo Video](https://img.youtube.com/vi/Y5avo5WrwwM/0.jpg)](https://www.youtube.com/watch?v=Y5avo5WrwwM)

# Installation

Download the `com.fredemmott.audiooutputswitch.streamDeckPlugin` file from [the releases page](https://github.com/fredemmott/StreamDeck-AudioOutputSwitcher/releases), and double-click it.

# Notes

This uses undocumented and unsupported Windows APIs. These have apparently worked since Windows 7, but they
might stop working at any time or have unexpected side effects.


# FAQ

## Changing both 'communication' and 'default'

Use a multi-action switch, not a normal multi-action:

![image](https://user-images.githubusercontent.com/360927/206601016-e8785e16-edf9-4c6e-8829-1c54b9acaeaa.png)

## MacOS: "Sound effects" aren't changing, or are changing when I don't want them to

This is a MacOS bug that only Apple can fix.

# Getting Help

Check [the troubleshooting guide](TROUBLESHOOTING.md) guide. I make this for my own use, and share in the hope that others find it useful - I am unable to offer support, or to act on bug reports or feature requests. Do not contact me for help via any means, including GitHub, Discord, Twitter, Reddit, or email. This software is used by many, and I do generally fix it when something changes to break it, but I do not guarantee this, and I'm not able to help with anyone's specific issues.

If 'fuzzy matching' is required - or not functioning properly for you - ask your device manufacturer to fix their device/drivers to not change device IDs; Microsoft requires that these do not change.

# Thanks

- Thanks to "EreTIk" for finding/documenting the COM interface.
- Thanks to "LordValgor" for the idea of making this plugin.

# License

This project is [MIT-licensed](LICENSE), except for the icons.

The upstream image files are proprietary, so this fork does not ship them. The icons in `sdPlugin/` are taken from [Medivis/StreamDeck-AudioSwitcher](https://github.com/Medivis/StreamDeck-AudioSwitcher), which generated them from [Font Awesome Free](https://fontawesome.com) 6.5.2 icons (`headphones-simple`, `display`, `volume-high`, `sliders`) by Fonticons, Inc., licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). See [art/fontawesome/LICENSE.txt](art/fontawesome/LICENSE.txt). They keep the upstream file names (`headphones`, `speakers`, `active`, `inactive`, `glyphicons-basic-140-adjust`), so buttons placed with an earlier version still find their images.
