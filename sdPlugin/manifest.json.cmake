{
  "Actions": [
    {
      "States": [
        {
          "Image": "headphones"
        },
        {
          "Image": "speakers"
        }
      ],
      "SupportedInMultiActions": false,
      "DisableAutomaticStates": true,
      "Icon": "headphones",
      "Name": "Toggle Audio Device",
      "Tooltip": "Switch between two audio devices.",
      "UUID": "com.fredemmott.audiooutputswitch.toggle"
    },
    {
      "SupportedInMultiActions": true,
      "DisableAutomaticStates": true,
      "Icon": "active",
      "Name": "Set Audio Device",
      "Tooltip": "Set a specific audio device",
      "UUID": "com.fredemmott.audiooutputswitch.set",
      "States": [
        {
          "Image": "active"
        },
        {
          "Image": "inactive"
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
  "Icon": "headphones",
  "Category": "Audio Devices",
  "CategoryIcon": "glyphicons-basic-140-adjust",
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
