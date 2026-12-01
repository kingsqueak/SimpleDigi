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
