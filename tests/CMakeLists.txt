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

# JTTY (WSJT-X 3.3): the source codec and the frame decoder against results
# WSJT-X's Fortran gave (tests/jtty), and the receiver against WSJT-X's rjtty
# on the corpus recordings (skipped when absent). The vectors are made with
# integer arithmetic and sqrtf only; built without fused multiply-add so the
# frame decoder adds as it did when they were made, on every machine.
add_executable(jtty_test jtty_test.cxx
  ${PROJECT_SOURCE_DIR}/modems/jtty/jtty_codec.cxx
  ${PROJECT_SOURCE_DIR}/modems/jtty/jtty_fec.cxx)
target_include_directories(jtty_test PRIVATE ${PROJECT_SOURCE_DIR}/modems/jtty)
target_compile_options(jtty_test PRIVATE -ffp-contract=off)
add_test(NAME jtty_vectors COMMAND jtty_test ${CMAKE_CURRENT_SOURCE_DIR}/jtty)
# Transmit (S6b): the encoder and waveform against WSJT-X's (tests/jtty/tx.txt,
# bit for bit), the over's rules, and a loopback through the receiver.
add_executable(jtty_tx_test jtty_tx_test.cxx)
target_link_libraries(jtty_tx_test PRIVATE simpledigi_modems)
add_test(NAME jtty_tx COMMAND jtty_tx_test ${CMAKE_CURRENT_SOURCE_DIR}/jtty)
add_test(NAME jtty_corpus
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/jtty_check.py --decoder $<TARGET_FILE:jtty_decode>)
set_tests_properties(jtty_corpus PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)

# The CW scanner (modems/cw/view_cw): Morse stations at seven speeds mixed
# into noise are each listed once with their text, and noise alone and a
# steady carrier are not listed.
add_test(NAME cw_scan
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cw_scan_check.py
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/cw_scan)
set_tests_properties(cw_scan PROPERTIES TIMEOUT 300)

# The CW decoder's narrow filter (modems/cw/cw_rx.h): it finds a station
# tuned 40 Hz off, moves onto it and copies it where the 150 Hz filter alone
# cannot, follows the speed, passes over a steady carrier, and stays put on
# noise alone.
add_test(NAME cw_narrow
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cw_narrow_check.py
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/cw_narrow)
set_tests_properties(cw_narrow PROPERTIES TIMEOUT 120)

# The RTTY receiver that finds whole characters (code review 2026-12-07,
# stage 9 item 4, IQ#9).
add_test(NAME rtty_framing
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/rtty_framing_check.py
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/rtty_framing)
set_tests_properties(rtty_framing PROPERTIES TIMEOUT 120)

# Coherent BPSK: bits read against the station's carrier (code review
# 2026-12-07, stage 9 item 4, IQ#8).
add_test(NAME psk_coherent
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/psk_coherent_check.py
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/psk_coherent)
set_tests_properties(psk_coherent PROPERTIES TIMEOUT 120)

# The MFSK decoder's search for the station's tones (code review 2026-12-07,
# stage 9 item 4, IQ#13).
add_test(NAME mfsk_search
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/mfsk_search_check.py
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/mfsk_search)
set_tests_properties(mfsk_search PROPERTIES TIMEOUT 120)

# The PSK signal browser (modems/psk/viewpsk): BPSK, QPSK and PSK-R stations near the noise
# is listed with its text, other modes are not read as PSK, and noise alone
# lists nothing.
add_test(NAME psk_scan
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/psk_scan_check.py
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/psk_scan)
set_tests_properties(psk_scan PROPERTIES TIMEOUT 300)

# The RTTY signal browser: a channel searches again 15 s after its signal goes,
# so a station arriving where a blip or another station was is listed.
add_test(NAME rtty_scan
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/rtty_scan_check.py
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/rtty_scan)
set_tests_properties(rtty_scan PROPERTIES TIMEOUT 300)

# The sensitivity sweep (tests/sweep.py, tests/sweep/README.md): two quick modes
# through the IQ path (the engine's decimator and channel, modem_decode -iq),
# which must land within the spread of the audio baseline. Skipped without numpy.
add_test(NAME sweep_tool
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/sweep.py
  --decoder $<TARGET_FILE:modem_decode> --modes BPSK63,MT63-1KS --trials 4 --iq 48000
  --compare ${CMAKE_CURRENT_SOURCE_DIR}/sweep/awgn.json)
set_tests_properties(sweep_tool PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)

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
# SigID's trial decoders: look-alikes SigID leaves undecided (MFSK16 and
# Olivia 8/125 at 0 dB, THOR Micro) named rightly; none named on plain noise.
add_test(NAME sigid_trials
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/sigid/trials_check.py
  --scan $<TARGET_FILE:sigid_scan> --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/sigid_trials)
set_tests_properties(sigid_trials PROPERTIES TIMEOUT 600)

# Every test has a time limit (modem_decode also caps transmit audio and text).
set_tests_properties(registry PROPERTIES TIMEOUT 60)
set_tests_properties(image_mfsk image_mfsk_grey image_thor image_thor_grey PROPERTIES TIMEOUT 300)
set_tests_properties(rsid_loop rsid_loop_0db PROPERTIES TIMEOUT 600)
set_tests_properties(sigid_subset PROPERTIES TIMEOUT 300)

# ---- modernised modems (docs/MODERNISING.md) ---------------------------------
# A modernised modem reaches the world through its context and nothing else.
# Two tests hold that: modern_alone links the modernised modems with their
# base class, the host's spectrum (host/audio_spectrum.cxx) and the DSP
# library ONLY (no shim, no fldigi modem base, no settings), so a global used
# anywhere in them is a link error; then it checks the host's spectrum (two
# PSK modems share one, and one finds its signal with it) and runs
# two PSK modems on one stream of audio, two RTTY modems with different
# settings on another, two SCAMP modems on a third, two Throb modems on a
# fourth, two DominoEX modems on a fifth, two MT63 modems on a sixth, a
# NAVTEX and a SITOR-B modem on a seventh, two Olivia modems on an eighth,
# two Contestia modems on a ninth, two MFSK modems (with pictures) on a
# tenth, two THOR modems on an eleventh, two CW modems (three decoders)
# on a twelfth, Hell decoders on a thirteenth, two FSQ modems on a
# fourteenth, two IFKP modems on a fifteenth and two WEFAX modems on a
# sixteenth.
# modern_guard reads the sources for an include or a name that is not
# allowed, and says where it is.
# A modem that is modernised adds its directory and its sources here.
set(MODERNISED_DIRS
  ${PROJECT_SOURCE_DIR}/modems/psk
  ${PROJECT_SOURCE_DIR}/modems/rtty
  ${PROJECT_SOURCE_DIR}/modems/scamp
  ${PROJECT_SOURCE_DIR}/modems/throb
  ${PROJECT_SOURCE_DIR}/modems/dominoex
  ${PROJECT_SOURCE_DIR}/modems/mt63
  ${PROJECT_SOURCE_DIR}/modems/navtex
  ${PROJECT_SOURCE_DIR}/modems/olivia
  ${PROJECT_SOURCE_DIR}/modems/olivia/jalocha
  ${PROJECT_SOURCE_DIR}/modems/contestia
  ${PROJECT_SOURCE_DIR}/modems/mfsk
  ${PROJECT_SOURCE_DIR}/modems/thor
  ${PROJECT_SOURCE_DIR}/modems/cw
  ${PROJECT_SOURCE_DIR}/modems/feld
  ${PROJECT_SOURCE_DIR}/modems/fsq
  ${PROJECT_SOURCE_DIR}/modems/ifkp
  ${PROJECT_SOURCE_DIR}/modems/jtty
  ${PROJECT_SOURCE_DIR}/modems/wefax)
add_executable(modern_alone modern_alone.cxx
  ${PROJECT_SOURCE_DIR}/modems/base/modem_base.cxx
  ${PROJECT_SOURCE_DIR}/host/audio_spectrum.cxx
  ${PROJECT_SOURCE_DIR}/modems/psk/psk.cxx
  ${PROJECT_SOURCE_DIR}/modems/psk/pskcoeff.cxx
  ${PROJECT_SOURCE_DIR}/modems/psk/pskeval.cxx
  ${PROJECT_SOURCE_DIR}/modems/psk/pskvaricode.cxx
  ${PROJECT_SOURCE_DIR}/modems/psk/viewpsk.cxx
  ${PROJECT_SOURCE_DIR}/modems/rtty/rtty.cxx
  ${PROJECT_SOURCE_DIR}/modems/rtty/rtty_framer.cxx
  ${PROJECT_SOURCE_DIR}/modems/rtty/view_rtty.cxx
  ${PROJECT_SOURCE_DIR}/modems/scamp/scamp.cxx
  ${PROJECT_SOURCE_DIR}/modems/scamp/scamp_protocol.cxx
  ${PROJECT_SOURCE_DIR}/modems/throb/throb.cxx
  ${PROJECT_SOURCE_DIR}/modems/dominoex/dominoex.cxx
  ${PROJECT_SOURCE_DIR}/modems/dominoex/dominovar.cxx
  ${PROJECT_SOURCE_DIR}/modems/mt63/mt63.cxx
  ${PROJECT_SOURCE_DIR}/modems/mt63/mt63base.cxx
  ${PROJECT_SOURCE_DIR}/modems/mt63/dsp.cxx
  ${PROJECT_SOURCE_DIR}/modems/navtex/navtex.cxx
  ${PROJECT_SOURCE_DIR}/modems/olivia/olivia.cxx
  ${PROJECT_SOURCE_DIR}/modems/contestia/contestia.cxx
  ${PROJECT_SOURCE_DIR}/modems/mfsk/mfsk.cxx
  ${PROJECT_SOURCE_DIR}/modems/mfsk/mfsk_search.cxx
  ${PROJECT_SOURCE_DIR}/modems/thor/thor.cxx
  ${PROJECT_SOURCE_DIR}/modems/thor/thorvaricode.cxx
  ${PROJECT_SOURCE_DIR}/modems/cw/cw.cxx
  ${PROJECT_SOURCE_DIR}/modems/cw/cw_rx.cxx
  ${PROJECT_SOURCE_DIR}/modems/cw/morse.cxx
  ${PROJECT_SOURCE_DIR}/modems/cw/view_cw.cxx
  ${PROJECT_SOURCE_DIR}/modems/feld/feld.cxx
  ${PROJECT_SOURCE_DIR}/modems/feld/feldfonts.cxx
  ${PROJECT_SOURCE_DIR}/tools/hell_ocr.cxx
  ${PROJECT_SOURCE_DIR}/modems/fsq/fsq.cxx
  ${PROJECT_SOURCE_DIR}/modems/ifkp/ifkp.cxx
  ${PROJECT_SOURCE_DIR}/modems/ifkp/tux.cxx
  ${PROJECT_SOURCE_DIR}/modems/wefax/wefax.cxx
  ${PROJECT_SOURCE_DIR}/modems/wefax/wefax-pic.cxx
  ${PROJECT_SOURCE_DIR}/dsp/fftfilt.cxx
  ${PROJECT_SOURCE_DIR}/modems/mfsk/interleave.cxx
  ${PROJECT_SOURCE_DIR}/modems/mfsk/mfskvaricode.cxx
  ${PROJECT_SOURCE_DIR}/dsp/filters.cxx
  ${PROJECT_SOURCE_DIR}/dsp/misc.cxx
  ${PROJECT_SOURCE_DIR}/dsp/viterbi.cxx
  ${PROJECT_SOURCE_DIR}/host/settings_store.cxx
  ${PROJECT_SOURCE_DIR}/modems/rsid/rsid.cxx
  ${PROJECT_SOURCE_DIR}/sigid/features.cxx
  ${PROJECT_SOURCE_DIR}/sigid/segment.cxx
  ${PROJECT_SOURCE_DIR}/sigid/sigid.cxx
  ${PROJECT_SOURCE_DIR}/sigid/sigid_trx.cxx
  ${PROJECT_SOURCE_DIR}/sigid/signatures.cxx
  ${PROJECT_SOURCE_DIR}/sigid/trials.cxx
  ${PROJECT_SOURCE_DIR}/sigid/verify.cxx)
target_link_libraries(modern_alone PRIVATE ${SIMPLEDIGI_AUDIO_LIBS})   # libsamplerate: RSID's resampler
target_include_directories(modern_alone PRIVATE $<TARGET_PROPERTY:simpledigi_modems,INTERFACE_INCLUDE_DIRECTORIES>
  ${PROJECT_SOURCE_DIR}/tools)
target_compile_definitions(modern_alone PRIVATE $<TARGET_PROPERTY:simpledigi_modems,INTERFACE_COMPILE_DEFINITIONS>)
target_compile_options(modern_alone PRIVATE $<TARGET_PROPERTY:simpledigi_modems,INTERFACE_COMPILE_OPTIONS>)
if(SIMPLEDIGI_PACKAGE AND MINGW)
  # Modems are large objects (half a megabyte and more) and several are locals
  # here: more than MinGW's 2 MB stack.
  target_link_options(modern_alone PRIVATE -static -Wl,--stack,33554432)
endif()
add_test(NAME modern_alone COMMAND modern_alone)
# host/ (the settings store, the spectrum, the transmit output) is held to
# the same rule: it is what replaced fldigi's globals. So are RSID and SigID,
# which listen beside a decoder with the host's ListenerContext (S4f); RSID
# includes rsid.h, its own header, which the rule names for the modems.
add_test(NAME modern_guard
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/modern_guard.py ${MODERNISED_DIRS}
          ${PROJECT_SOURCE_DIR}/host ${PROJECT_SOURCE_DIR}/modems/rsid ${PROJECT_SOURCE_DIR}/sigid)

# The identifications are the host's (host/txout.h): the call in Morse after a
# transmission is decoded by the CW modem; the pretone and the video ID make
# the transmission longer by what they should.
add_test(NAME host_ids
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/id_check.py
  --decoder $<TARGET_FILE:modem_decode> --workdir ${CMAKE_CURRENT_BINARY_DIR}/host_ids)
