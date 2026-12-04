configure_file(
  manifest.json.cmake
  manifest.json
  NEWLINE_STYLE UNIX
)
file(GLOB STATIC_FILES *.png)
install(
  FILES
  ${STATIC_FILES}
  ${CMAKE_CURRENT_BINARY_DIR}/manifest.json
  DESTINATION
  .
)
# Linux implementation (PipeWire via pactl) and its installer. PROGRAMS keeps
# the executable bit, which OpenDeck needs to launch the script.
install(
  PROGRAMS
  sdaudioswitch-linux.py
  install-linux.sh
  DESTINATION
  .
)
install(
  DIRECTORY
  propertyinspector
  DESTINATION
  .
)
