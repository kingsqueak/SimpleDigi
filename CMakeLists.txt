cmake_minimum_required(VERSION 3.20)
project(SimpleDigi VERSION 0.0.1 LANGUAGES C CXX)

# gnu++17: the code copied from fldigi relies on GNU extensions (M_PI and others).
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# -O2, as fldigi and TCIdigi are built.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
# A build for a package (scripts/build-engine.sh): libsndfile and libsamplerate
# are compiled from their release sources and linked statically, and so is the
# C++ runtime where the system does not supply it, so that the engine needs
# nothing a clean machine lacks. libsndfile is built without its optional
# codecs: the engine reads and writes WAV only.
option(SIMPLEDIGI_PACKAGE "Build the engine for a package: its libraries linked statically" OFF)
if(SIMPLEDIGI_PACKAGE)
  include(FetchContent)
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
  set(BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
  set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(ENABLE_EXTERNAL_LIBS OFF CACHE BOOL "" FORCE)
  set(ENABLE_MPEG OFF CACHE BOOL "" FORCE)
  set(ENABLE_CPACK OFF CACHE BOOL "" FORCE)
  set(ENABLE_PACKAGE_CONFIG OFF CACHE BOOL "" FORCE)
  set(INSTALL_PKGCONFIG_MODULE OFF CACHE BOOL "" FORCE)
  set(INSTALL_MANPAGES OFF CACHE BOOL "" FORCE)
  set(LIBSAMPLERATE_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(LIBSAMPLERATE_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(sndfile
    URL https://github.com/libsndfile/libsndfile/releases/download/1.2.2/libsndfile-1.2.2.tar.xz
    URL_HASH SHA256=3799ca9924d3125038880367bf1468e53a1b7e3686a934f098b7e1d286cdb80e)
  FetchContent_Declare(samplerate
    URL https://github.com/libsndfile/libsamplerate/releases/download/0.2.2/libsamplerate-0.2.2.tar.xz
    URL_HASH SHA256=3258da280511d24b49d6b08615bbe824d0cacc9842b0e4caf11c52cf2b043893)
  # Both ask for a CMake older than CMake 4 still pretends to be.
  set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
  FetchContent_MakeAvailable(sndfile samplerate)
  set(SIMPLEDIGI_AUDIO_LIBS sndfile samplerate)
  # PortAudio for sound cards (engine/soundcard.cxx), static. On Linux it
  # needs ALSA's headers to build and libasound at run time.
  # Built in a macOS package 2026-12-04; Linux and Windows not yet.
  set(PA_BUILD_SHARED OFF CACHE BOOL "" FORCE)
  set(PA_BUILD_STATIC ON CACHE BOOL "" FORCE)
  set(PA_USE_JACK OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(portaudio
    URL https://files.portaudio.com/archives/pa_stable_v190700_20210406.tgz
    URL_HASH SHA256=47efbf42c77c19a05d22e627d42873e991ec0c1357219c0d74ce6a2948cb2def)
  FetchContent_MakeAvailable(portaudio)
  FetchContent_GetProperties(portaudio SOURCE_DIR portaudio_src)
  # BUILD_INTERFACE: PortAudio exports this target for install, and CMake
  # refuses a plain path inside the build folder on an exported target.
  target_include_directories(portaudio_static INTERFACE $<BUILD_INTERFACE:${portaudio_src}/include>)
  set(SIMPLEDIGI_PORTAUDIO_LIBS portaudio_static)
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SNDFILE REQUIRED IMPORTED_TARGET sndfile)
  pkg_check_modules(SAMPLERATE REQUIRED IMPORTED_TARGET samplerate)
  set(SIMPLEDIGI_AUDIO_LIBS PkgConfig::SNDFILE PkgConfig::SAMPLERATE)
  # Sound cards (engine/soundcard.cxx, docs/ENGINE-PLAN.md section 2b).
  pkg_check_modules(PORTAUDIO REQUIRED IMPORTED_TARGET portaudio-2.0)
  set(SIMPLEDIGI_PORTAUDIO_LIBS PkgConfig::PORTAUDIO)
endif()

# compat/config.h.in -> <build>/generated/config.h
include(CheckCXXSourceCompiles)
include(CheckIncludeFileCXX)
set(CMAKE_REQUIRED_LIBRARIES Threads::Threads)
# Compile a real call, not check_cxx_symbol_exists: that takes the function's
# address, which fails for functions glibc overloads in C++ (strcasestr).
function(simpledigi_check_call var header call)
  check_cxx_source_compiles("#include <${header}>
int main() { ${call}; return 0; }" ${var})
endfunction()
simpledigi_check_call(HAVE_CLOCK_GETTIME "time.h"
  "struct timespec t; clock_gettime(CLOCK_REALTIME, &t)")
simpledigi_check_call(HAVE_SEM_TIMEDWAIT "semaphore.h"
  "sem_t s; struct timespec t = {0, 0}; sem_timedwait(&s, &t)")
simpledigi_check_call(HAVE_GMTIME_R "time.h"
  "time_t t = 0; struct tm r; gmtime_r(&t, &r)")
simpledigi_check_call(HAVE_STRNLEN "string.h" "strnlen(\"a\", 4)")
simpledigi_check_call(HAVE_STRCASESTR "string.h" "strcasestr(\"ab\", \"B\")")
simpledigi_check_call(HAVE_STRLCPY "string.h" "char b[4]; strlcpy(b, \"a\", 4)")
simpledigi_check_call(HAVE_SETENV "stdlib.h" "setenv(\"A\", \"b\", 1)")
simpledigi_check_call(HAVE_UNSETENV "stdlib.h" "unsetenv(\"A\")")
check_include_file_cxx(sys/time.h HAVE_SYS_TIME_H)
check_include_file_cxx(termios.h  HAVE_TERMIOS_H)
unset(CMAKE_REQUIRED_LIBRARIES)
configure_file(compat/config.h.in generated/config.h)

# The modems, their DSP code, RSID, SigID and the host's pieces (host/).
# No GUI toolkit belongs on any include or link line here.
# OBJECT, not STATIC: each modems/<name>/register.cxx adds its modes to the
# registry from a static initialiser that nothing references by name, and a
# linker drops unreferenced members of a static archive.
add_library(simpledigi_modems OBJECT
  modems/base/modem_base.cxx
  modems/base/registry.cxx
  host/txout.cxx
  host/idfont.cxx
  host/settings_store.cxx
  host/audio_spectrum.cxx
  host/level_lift.cxx
  modems/contestia/contestia.cxx
  modems/contestia/register.cxx
  modems/cw/cw.cxx
  modems/cw/cw_rx.cxx
  modems/cw/morse.cxx
  modems/cw/register.cxx
  modems/cw/view_cw.cxx
  modems/dominoex/register.cxx
  modems/dominoex/dominoex.cxx
  modems/dominoex/dominovar.cxx
  modems/feld/feld.cxx
  modems/feld/feldfonts.cxx
  modems/feld/register.cxx
  modems/fsq/fsq.cxx
  modems/fsq/register.cxx
  modems/ifkp/ifkp.cxx
  modems/ifkp/register.cxx
  modems/ifkp/tux.cxx
  modems/jtty/jtty.cxx
  modems/jtty/jtty_codec.cxx
  modems/jtty/jtty_fec.cxx
  modems/jtty/jtty_rx.cxx
  modems/jtty/jtty_tx.cxx
  modems/jtty/register.cxx
  modems/wefax/register.cxx
  modems/wefax/wefax.cxx
  modems/wefax/wefax-pic.cxx
  modems/mfsk/interleave.cxx
  modems/mfsk/mfsk.cxx
  modems/mfsk/mfsk_search.cxx
  modems/mfsk/register.cxx
  modems/mfsk/mfskvaricode.cxx
  modems/mt63/register.cxx
  modems/mt63/dsp.cxx
  modems/mt63/mt63.cxx
  modems/mt63/mt63base.cxx
  modems/navtex/register.cxx
  modems/navtex/navtex.cxx
  modems/olivia/olivia.cxx
  modems/olivia/register.cxx
  modems/psk/register.cxx
  modems/psk/psk.cxx
  modems/psk/pskcoeff.cxx
  modems/psk/pskeval.cxx
  modems/psk/pskvaricode.cxx
  modems/psk/viewpsk.cxx
  modems/rtty/register.cxx
  modems/rsid/rsid.cxx
  modems/rtty/rtty.cxx
  modems/rtty/rtty_framer.cxx
  modems/rtty/view_rtty.cxx
  modems/scamp/register.cxx
  modems/scamp/scamp.cxx
  modems/scamp/scamp_protocol.cxx
  modems/throb/register.cxx
  modems/thor/register.cxx
  modems/thor/thor.cxx
  modems/thor/thorvaricode.cxx
  modems/throb/throb.cxx
  sigid/features.cxx
  sigid/segment.cxx
  sigid/sigid.cxx
  sigid/sigid_trx.cxx
  sigid/signatures.cxx
  sigid/trials.cxx
  sigid/verify.cxx
  dsp/fftfilt.cxx
  dsp/filters.cxx
  dsp/misc.cxx
  dsp/viterbi.cxx
)

# The JTTY waveform follows WSJT-X's float arithmetic step by step: no fused
# multiply-adds, so it is the same sample for sample on every machine.
# The codec and FEC too: tests/jtty_test builds them this way, so what it checks
# is what the engine ships.
set_source_files_properties(modems/jtty/jtty_tx.cxx modems/jtty/jtty_codec.cxx modems/jtty/jtty_fec.cxx
  PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")

# Order matters: compat/include (tcidigi_version.h) comes first.
target_include_directories(simpledigi_modems PUBLIC
  compat/include
  ${CMAKE_CURRENT_BINARY_DIR}/generated
  compat
  compat/fldigi
  host
  modems/base
  modems/contestia
  modems/cw
  modems/dominoex
  modems/feld
  modems/fsq
  modems/ifkp
  modems/jtty
  modems/wefax
  modems/mfsk
  modems/mt63
  modems/navtex
  modems/olivia
  modems/psk
  modems/rsid
  modems/rtty
  modems/scamp
  modems/thor
  modems/throb
  sigid
  dsp
)
target_compile_definitions(simpledigi_modems PUBLIC BUILD_FLDIGI)

# The code copied from fldigi is not warning-clean.
target_compile_options(simpledigi_modems PUBLIC -w)
target_link_libraries(simpledigi_modems PUBLIC
  ${SIMPLEDIGI_AUDIO_LIBS} Threads::Threads)
if(SIMPLEDIGI_PACKAGE AND MINGW)
  # Everything from MSYS2 goes into the .exe: libstdc++, libgcc, winpthread.
  target_link_options(simpledigi_modems PUBLIC -static)
elseif(SIMPLEDIGI_PACKAGE AND NOT APPLE)
  target_link_options(simpledigi_modems PUBLIC -static-libstdc++ -static-libgcc)
endif()

if(WIN32)
  if(NOT MINGW)
    message(FATAL_ERROR "On Windows, build with MSYS2 MinGW-w64 (not MSVC).")
  endif()
  # Defined by fldigi's configure script on Windows.
  target_compile_definitions(simpledigi_modems PUBLIC __WOE32__ _WINDOWS)
  target_compile_options(simpledigi_modems PUBLIC -mthreads)
  target_link_options(simpledigi_modems PUBLIC -mthreads)
  target_link_libraries(simpledigi_modems PUBLIC ws2_32 winmm)   # winmm: timeBeginPeriod, which fldigi's CW keying used (none now; not taken out untried on Windows)
endif()

# engine/iq.cxx: the engine's IQ decimator and channel, for -iq (plain DSP, no engine).
add_executable(modem_decode tools/modem_decode.cxx tools/decode_sink.cxx tools/hell_ocr.cxx tools/pnm.cxx engine/iq.cxx)
target_link_libraries(modem_decode PRIVATE simpledigi_modems)
target_include_directories(modem_decode PRIVATE tools engine)

# JTTY over 12 kHz WAV files, printing what WSJT-X's rjtty prints (tests/jtty_check.py).
add_executable(jtty_decode tools/jtty_decode.cxx)
target_link_libraries(jtty_decode PRIVATE simpledigi_modems)

# SigID over WAV files (TCIdigi's sigid-scan): prints hits and candidates as JSON lines; --trials runs its trial decoders.
add_executable(sigid_scan tools/sigid_scan.cxx)
target_link_libraries(sigid_scan PRIVATE simpledigi_modems)

include(CTest)
add_subdirectory(engine)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
