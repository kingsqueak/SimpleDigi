# End-to-end tests of simpledigi-engine: the engine, the command-line client
# and (for engine_tci) a fake TCI server, all on loopback. No radio, no sound
# card. engine_tci plays a recording in real time, so it takes about 30 s.
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(e2e
  ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/e2e.py
  --engine $<TARGET_FILE:simpledigi-engine>
  --decoder $<TARGET_FILE:modem_decode>
  --cli ${PROJECT_SOURCE_DIR}/clients/sdcli.py
  --fake ${CMAKE_CURRENT_SOURCE_DIR}/tci_fake.py
  --corpus ${PROJECT_SOURCE_DIR}/tests/corpus/clean
  --decoder-tests ${PROJECT_SOURCE_DIR}/tests/image_check.py
  --work ${CMAKE_CURRENT_BINARY_DIR})

add_test(NAME engine_protocol COMMAND ${e2e} protocol)
add_test(NAME engine_wav COMMAND ${e2e} wav)
add_test(NAME engine_tci COMMAND ${e2e} tci)
add_test(NAME engine_image COMMAND ${e2e} image)
set_tests_properties(engine_protocol engine_wav engine_tci engine_image PROPERTIES TIMEOUT 300)
