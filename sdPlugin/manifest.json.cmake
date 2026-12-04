{
  "Actions": [
    {
      "States": [
        {
          "Image": "toggle-primary"
        },
        {
          "Image": "toggle-secondary"
        }
      ],
      "SupportedInMultiActions": false,
      "DisableAutomaticStates": true,
      "Icon": "action-toggle",
      "Name": "Toggle Audio Device",
      "Tooltip": "Switch between two audio devices.",
      "UUID": "com.fredemmott.audiooutputswitch.toggle"
    },
    {
      "SupportedInMultiActions": true,
      "DisableAutomaticStates": true,
      "Icon": "action-set",
      "Name": "Set Audio Device",
      "Tooltip": "Set a specific audio device",
      "UUID": "com.fredemmott.audiooutputswitch.set",
      "States": [
        {
          "Image": "set-active"
        },
        {
          "Image": "set-inactive"
        }
      ]
    }
  ],
  "Author": "Fred Emmott",
  "CodePathMac": "sdaudioswitch",
  "CodePathWin": "sdaudioswitch.exe",
  "CodePathLin": "sdaudioswitch-linux.py",
  "Description": "Toggle or set the active audio devices.",
  "Name": "Audio Switcher",
  "PropertyInspectorPath": "propertyinspector/index.html",
  "Icon": "plugin",
  "Category": "Audio Devices",
  "CategoryIcon": "category",
  "Version": "${CMAKE_PROJECT_VERSION}",
  "OS": [
    {
      "Platform": "windows",
      "MinimumVersion": "10"
    },
    {
      "Platform": "mac",
      "MinimumVersion": "${CMAKE_OSX_DEPLOYMENT_TARGET}"
    },
    {
      "Platform": "linux",
      "MinimumVersion": "0"
    }
  ],
  "SDKVersion": 2,
  "Software": {
    "MinimumVersion": "4.1"
  }
}
