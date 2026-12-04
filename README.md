## Linux (OpenDeck)

On Linux the plugin runs under [OpenDeck](https://github.com/nekename/OpenDeck) and drives PipeWire through `pactl`. `sdPlugin/sdaudioswitch-linux.py` is a stdlib-only Python script that implements both actions and speaks the same property-inspector protocol, so button settings are the same on every platform. Already playing streams are moved to the new device, and the button state follows the real default device. The Windows-only "Role" option is hidden on Linux.

Needs `python3` and `pactl` (Arch: `sudo pacman -S --needed python libpulse pipewire-pulse`). After installing the `.streamDeckPlugin` in OpenDeck, run `./install-linux.sh` inside the installed plugin folder (usually `~/.config/opendeck/plugins/com.fredemmott.audiooutputswitch.sdPlugin`): the archive cannot carry the Unix executable bit, and without it OpenDeck fails to start the script silently.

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

The icons in `sdPlugin/` are generated from [Font Awesome Free](https://fontawesome.com) 6.5.2 icons (`headphones-simple`, `display`, `volume-high`, `sliders`) by Fonticons, Inc., licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) - see [art/fontawesome/LICENSE.txt](art/fontawesome/LICENSE.txt). They were recolored and composed onto key backgrounds by [art/build_icons.py](art/build_icons.py):

```
python -I art/build_icons.py "C:\Program Files\Google\Chrome\Application\chrome.exe" sdPlugin
```

The property inspector's layout and styling are adapted from Morgan Scruggs' [Audio Switcher Plus](https://github.com/morganscruggs/StreamDeck-Audio_Switcher_Plus) (MIT).
