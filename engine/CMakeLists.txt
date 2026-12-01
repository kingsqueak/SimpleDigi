# simpledigi-engine: the engine process (docs/INTERFACE.md, docs/PROTOCOL.md).
add_executable(simpledigi-engine
  main.cxx
  server.cxx
  host.cxx
  modes.cxx
  settings.cxx
  tci.cxx
  ws.cxx
  net.cxx
)
target_link_libraries(simpledigi-engine PRIVATE simpledigi_modems)
# Note: simpledigi_modems passes -w (no warnings) to everything that links it,
# because the code copied from fldigi is not warning-clean, and a later -w
# beats -Wall. To see warnings for the engine's own code, compile one file by
# hand with the flags from build/compile_commands.json, -w removed, -Wall added.

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
