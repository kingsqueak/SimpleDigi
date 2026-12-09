# End-to-end tests of simpledigi-engine: the engine, the command-line client
# and a fake TCI server, all on loopback. No radio, no sound card: the
# transmit tests key nothing but engine/tests/tci_fake.py, which listens on
# 127.0.0.1 only. engine_tci plays a recording in real time (about 30 s);
# engine_tx and engine_tx_watchdog transmit in real time (about half a minute
# and a minute).
find_package(Python3 REQUIRED COMPONENTS Interpreter)

# Any WAV to 8 kHz mono, for handing a recording to modem_decode (Hell, read back by -ocr).
add_executable(wav8k wav8k.cxx)
target_link_libraries(wav8k PRIVATE PkgConfig::SNDFILE PkgConfig::SAMPLERATE)

# The IQ decimator and the window's spectrum, at 48 to 1536 kHz (no engine, no radio).
add_executable(iq_test iq_test.cxx ../iq.cxx)
target_include_directories(iq_test PRIVATE ../../host)
add_test(NAME engine_iq_dsp COMMAND iq_test)

# The receive level lift ahead of the decoders (host/level_lift.h; code review 2026-12-07, stage 8).
add_executable(level_lift_test level_lift_test.cxx ../../host/level_lift.cxx)
target_include_directories(level_lift_test PRIVATE ../../host ../../dsp)
add_test(NAME engine_level_lift COMMAND level_lift_test)

# The callsign spotter and PSK Reporter's datagrams (S5e; no engine, no network).
add_executable(spot_test spot_test.cxx ../pskreporter.cxx ../net.cxx)
if(WIN32)
  target_link_libraries(spot_test PRIVATE ws2_32)
endif()
add_test(NAME engine_spot COMMAND spot_test)

set(e2e
  ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/e2e.py
  --engine $<TARGET_FILE:simpledigi-engine>
  --decoder $<TARGET_FILE:modem_decode>
  --cli ${PROJECT_SOURCE_DIR}/clients/sdcli.py
  --fake ${CMAKE_CURRENT_SOURCE_DIR}/tci_fake.py
  --corpus ${PROJECT_SOURCE_DIR}/tests/corpus/clean
  --decoder-tests ${PROJECT_SOURCE_DIR}/tests/image_check.py
  --wav8k $<TARGET_FILE:wav8k>
  --work ${CMAKE_CURRENT_BINARY_DIR})

add_test(NAME engine_protocol COMMAND ${e2e} protocol)
add_test(NAME engine_wav COMMAND ${e2e} wav)
add_test(NAME engine_tci COMMAND ${e2e} tci)
add_test(NAME engine_image COMMAND ${e2e} image)
# Design review 5 and 6: an overflowing event queue, a client that does not read.
add_test(NAME engine_flow COMMAND ${e2e} flow)
# Design review 7, 8, 10, 11, 12, 18, 19: protocol version 2.
add_test(NAME engine_protocol_v2 COMMAND ${e2e} v2)
set_tests_properties(engine_protocol engine_wav engine_tci engine_image engine_flow engine_protocol_v2 PROPERTIES TIMEOUT 300)

# Transmit (docs/PROTOCOL.md "Transmit", docs/INTERFACE.md section 4).
add_test(NAME engine_tx COMMAND ${e2e} tx)
add_test(NAME engine_tx_watchdog COMMAND ${e2e} watchdog)
# The transmit-safety findings of the design review (2026-12-01): delayed starts, rig commands, a stalled radio.
add_test(NAME engine_tx_safety COMMAND ${e2e} safety)
add_test(NAME engine_nbems COMMAND ${e2e} nbems)
# Spotted calls and PSK Reporter (S5e), to a collector on loopback.
add_test(NAME engine_spots COMMAND ${e2e} spots)
set_tests_properties(engine_spots PROPERTIES TIMEOUT 300)
# Receive and transmit extras (S5h): tx.wav, audio.record and the audio
# monitor (the engine's test output; no sound card is opened, nothing keyed).
add_test(NAME engine_extras COMMAND ${e2e} extras)
set_tests_properties(engine_extras PROPERTIES TIMEOUT 300)
# JTTY (S6a): WSJT-X's sample recording through decoder 0 and a second JTTY
# decoder beside three others; receive only (a fake radio, never keyed).
# Needs the full corpus (~/src/sigid-corpus/jtty); skipped without it.
add_test(NAME engine_jtty COMMAND ${e2e} jtty)
set_tests_properties(engine_jtty PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77)
set_tests_properties(engine_tx engine_tx_watchdog engine_tx_safety PROPERTIES TIMEOUT 300)
# The code review of 2026-12-07, stage 1 (transmit safety in the engine): the
# TCI queue around a key and an unkey, a radio still keyed after a lost link;
# rigctld that loses the unkey, a sound card that never plays out the end;
# NBEMS requests from web pages, tx.stop and stale text, a quiet holder, NBEMS off.
add_test(NAME engine_tx_safety_queue COMMAND ${e2e} safety_queue)
add_test(NAME engine_soundcard_ptt COMMAND ${e2e} soundcard_ptt)
add_test(NAME engine_nbems_guard COMMAND ${e2e} nbems_guard)
add_test(NAME engine_tx_stage2 COMMAND ${e2e} tx_stage2)
set_tests_properties(engine_tx_safety_queue engine_soundcard_ptt engine_nbems_guard engine_tx_stage2 PROPERTIES TIMEOUT 300)
# Wideband IQ over TCI (S3c): the window, its spectrum, the centre, iq.swap,
# decoding by RF frequency, and transmitting on the frequency received on.
add_test(NAME engine_iq COMMAND ${e2e} iq)
set_tests_properties(engine_iq PROPERTIES TIMEOUT 300)
# Decoders other than 0 on an IQ source, each on a channel of its own anywhere
# in the window (code review 2026-12-07, IQ#6).
add_test(NAME engine_iq_decoders COMMAND ${e2e} iq_decoders)
set_tests_properties(engine_iq_decoders PROPERTIES TIMEOUT 300)
# Several decoders in one engine (S4a, S4b): two PSK signals in one recording,
# decoder.create, decoder.destroy, decoder.list, and what each decoder keeps to itself.
add_test(NAME engine_decoders COMMAND ${e2e} decoders)
set_tests_properties(engine_decoders PROPERTIES TIMEOUT 300)
# Finding signals (S4j): rx.search, rx.set snap; settings.set of decoder 0's
# receive controls at work at once; the engine's own setting changes as events.
add_test(NAME engine_search COMMAND ${e2e} search)
set_tests_properties(engine_search PROPERTIES TIMEOUT 300)
# fldigi's and TCIdigi's settings (S2d): settings.import and --import-fldigi.
add_test(NAME engine_import COMMAND ${e2e} import)
set_tests_properties(engine_import PROPERTIES TIMEOUT 120)
# Sound cards (S2e): the engine's test device and a fake rigctld; no real card is opened.
add_test(NAME engine_soundcard COMMAND ${e2e} soundcard)
set_tests_properties(engine_soundcard PROPERTIES TIMEOUT 300)
# Sending pictures (S4g): tx.picture in MFSK, THOR, IFKP, FSQ and WEFAX through
# the fake radio, received by a second engine; tx.stop in the middle of a fax.
add_test(NAME engine_tx_picture COMMAND ${e2e} txpicture)
set_tests_properties(engine_tx_picture PROPERTIES TIMEOUT 900)
# Every mode transmits through the fake radio and is decoded from what the
# radio received. Four parts, so that ctest -j can run them side by side.
foreach(k 1 2 3 4)
  add_test(NAME engine_tx_modes_${k} COMMAND ${e2e} --shard ${k}/4 txmodes)
  set_tests_properties(engine_tx_modes_${k} PROPERTIES TIMEOUT 900)
endforeach()
# The code review of 2026-12-07, stage 3 (engine robustness): message sizes,
# JSON with many keys, places for clients, numbers and NaN from clients and
# the radio, files that cannot be read.
add_test(NAME engine_robustness COMMAND ${e2e} robustness)
set_tests_properties(engine_robustness PROPERTIES TIMEOUT 300)
