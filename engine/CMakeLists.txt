# simpledigi-engine: the engine process (docs/INTERFACE.md, docs/PROTOCOL.md).
add_executable(simpledigi-engine
  main.cxx
  server.cxx
  nbems.cxx
  pskreporter.cxx
  host.cxx
  settings.cxx
  fldigi_import.cxx
  tci.cxx
  soundcard.cxx
  rig_control.cxx
  monitor.cxx
  iq.cxx
  auth.cxx
  ws.cxx
  net.cxx
)
target_link_libraries(simpledigi-engine PRIVATE simpledigi_modems ${SIMPLEDIGI_PORTAUDIO_LIBS})
if(WIN32)
  target_link_libraries(simpledigi-engine PRIVATE shell32)   # CommandLineToArgvW
endif()

# The settings page of each modem setting (host/settings_table.inc), found
# from which modem's source reads it (tools/settings_groups.py). Written again when a source changes.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
get_target_property(modem_sources simpledigi_modems SOURCES)
list(TRANSFORM modem_sources PREPEND ${CMAKE_SOURCE_DIR}/)
set(groups_inc ${CMAKE_BINARY_DIR}/generated/settings_groups.inc)
add_custom_command(
  OUTPUT ${groups_inc}
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/settings_groups.py ${CMAKE_SOURCE_DIR} ${groups_inc}
  COMMAND ${CMAKE_COMMAND} -E touch ${groups_inc}
  DEPENDS ${CMAKE_SOURCE_DIR}/tools/settings_groups.py ${CMAKE_SOURCE_DIR}/host/settings_table.inc ${CMAKE_SOURCE_DIR}/engine/host.cxx ${modem_sources}
  COMMENT "Settings pages from the source"
  VERBATIM)
target_sources(simpledigi-engine PRIVATE ${groups_inc})
# Note: simpledigi_modems passes -w (no warnings) to everything that links it,
# because the code copied from fldigi is not warning-clean, and a later -w
# beats -Wall. To see warnings for the engine's own code, compile one file by
# hand with the flags from build/compile_commands.json, -w removed, -Wall added.

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
