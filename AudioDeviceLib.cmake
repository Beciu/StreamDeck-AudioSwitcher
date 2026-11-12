# AudioDeviceLib is vendored (originally https://github.com/fredemmott/AudioDeviceLib
# at 8cef359dd7920659a24aa1aabf9539fe2dffb01b) because both projects are archived
# and the plugin needs local fixes (container IDs, COM resource leaks).
add_subdirectory(
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party/AudioDeviceLib"
  "${CMAKE_CURRENT_BINARY_DIR}/third_party/AudioDeviceLib"
  EXCLUDE_FROM_ALL
)
