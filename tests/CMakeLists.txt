add_executable(
  device-matching-tests
  DeviceMatchingTests.cpp
  "${CMAKE_SOURCE_DIR}/Sources/DeviceMatching.cpp"
)
target_include_directories(device-matching-tests PRIVATE "${CMAKE_SOURCE_DIR}/Sources")
target_link_libraries(device-matching-tests AudioDeviceLib)
add_test(NAME device-matching COMMAND device-matching-tests)
