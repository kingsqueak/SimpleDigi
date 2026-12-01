find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(check
  ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check.py
  --decoder $<TARGET_FILE:modem_decode>
  --baseline ${CMAKE_CURRENT_SOURCE_DIR}/baseline.json)

# The few recordings committed in tests/corpus: always runs, also in CI.
add_test(NAME corpus_subset
  COMMAND ${check} --subset --corpus ${CMAKE_CURRENT_SOURCE_DIR}/corpus)

# The full corpus: $SIGID_CORPUS, or ~/src/sigid-corpus. Skipped when absent.
add_test(NAME corpus_full COMMAND ${check})

set_tests_properties(corpus_subset corpus_full PROPERTIES
  SKIP_RETURN_CODE 77 TIMEOUT 900)

# Every registered mode builds and reports the bandwidth its registry entry gives.
add_test(NAME registry COMMAND modem_decode --check-registry)

# Pictures: send a test card and receive it through the image-row hooks.
# Only the modes whose picture start fldigi tuned (mfsk.cxx recvchar) land in place.
add_test(NAME image_mfsk
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/image_check.py
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/image_mfsk
  MFSK16 MFSK32 MFSK64 MFSK128)
add_test(NAME image_mfsk_grey
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/image_check.py --grey
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/image_mfsk_grey
  MFSK16)
# THOR sends only its own picture sizes. The modes whose received picture lands
# in place (fldigi's picture start; the others need its manual phase control).
add_test(NAME image_thor
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/image_check.py --size 59x74
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/image_thor
  THOR8 THOR44 THOR100 THOR25x4)
add_test(NAME image_thor_grey
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/image_check.py --size 160x120 --grey
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/image_thor_grey
  THOR44)

# FSQ and IFKP: their own protocols (directed messages, heard list, replies) and pictures,
# by loopback through modem_decode (the corpus has no directed traffic).
add_test(NAME proto_fsq
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/proto_check.py
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/proto_fsq
  fsq_text fsq_directed fsq_message fsq_picture)
add_test(NAME proto_ifkp
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/proto_check.py
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/proto_ifkp
  ifkp_text ifkp_picture ifkp_avatar)
add_test(NAME wefax_loop
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/proto_check.py
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/wefax_loop
  wefax_picture)
set_tests_properties(proto_fsq proto_ifkp wefax_loop PROPERTIES TIMEOUT 300)

# RSID: the corpus has none, so send each mode's RSID with modem_decode tx -rsid
# and check the detector (running beside another modem) names it, clean and at 0 dB.
set(rsid_modes BPSK31 CW MFSK16 THOR22 DOMX22 MT63-1KL PSK125R 8PSK250 THROB2 OLIVIA-8/500 Cont-16/500 OLIVIA)
add_test(NAME rsid_loop
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/rsid_check.py
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/rsid ${rsid_modes})
add_test(NAME rsid_loop_0db
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/rsid_check.py --snr 0
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/rsid0 ${rsid_modes})

# SigID: identification rate (exact / look-alike group / family) against tests/sigid/baseline.json.
add_test(NAME sigid_subset
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/sigid/check_sigid.py
  --scan $<TARGET_FILE:sigid_scan> --corpus ${CMAKE_CURRENT_SOURCE_DIR}/corpus --sets clean,awgn3 --key subset)
# The full corpus (about 5 minutes); skipped when $SIGID_CORPUS / ~/src/sigid-corpus is absent.
add_test(NAME sigid_full
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/sigid/check_sigid.py
  --scan $<TARGET_FILE:sigid_scan> --key full)
set_tests_properties(sigid_full PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1800)

# Every test has a time limit (modem_decode also caps transmit audio and text).
set_tests_properties(registry PROPERTIES TIMEOUT 60)
set_tests_properties(image_mfsk image_mfsk_grey image_thor image_thor_grey PROPERTIES TIMEOUT 300)
set_tests_properties(rsid_loop rsid_loop_0db PROPERTIES TIMEOUT 600)
set_tests_properties(sigid_subset PROPERTIES TIMEOUT 300)
