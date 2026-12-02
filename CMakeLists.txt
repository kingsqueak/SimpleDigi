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
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SNDFILE REQUIRED IMPORTED_TARGET sndfile)
  pkg_check_modules(SAMPLERATE REQUIRED IMPORTED_TARGET samplerate)
  set(SIMPLEDIGI_AUDIO_LIBS PkgConfig::SNDFILE PkgConfig::SAMPLERATE)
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

# The modems, their DSP code and the headless stand-ins for the rest of fldigi.
# No GUI toolkit belongs on any include or link line here.
# OBJECT, not STATIC: each modems/<name>/register.cxx adds its modes to the
# registry from a static initialiser that nothing references by name, and a
# linker drops unreferenced members of a static archive.
add_library(simpledigi_modems OBJECT
  modems/base/modem.cxx
  modems/base/modem_base.cxx
  modems/base/registry.cxx
  host/txout.cxx
  host/idfont.cxx
  compat/bridge.cxx
  modems/contestia/contestia.cxx
  modems/contestia/register.cxx
  modems/cw/cw.cxx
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
  modems/fsq/fsq_station.cxx
  modems/fsq/register.cxx
  modems/ifkp/ifkp.cxx
  modems/ifkp/register.cxx
  modems/ifkp/tux.cxx
  modems/wefax/register.cxx
  modems/wefax/wefax.cxx
  modems/wefax/wefax-pic.cxx
  modems/mfsk/interleave.cxx
  modems/mfsk/mfsk.cxx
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
  modems/rtty/fsk.cxx
  modems/rtty/rtty.cxx
  modems/rtty/view_rtty.cxx
  modems/scamp/register.cxx
  modems/scamp/scamp.cxx
  modems/scamp/scamp_protocol.cxx
  modems/scamp/view_scamp.cxx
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
  sigid/verify.cxx
  dsp/fftfilt.cxx
  dsp/filters.cxx
  dsp/misc.cxx
  dsp/viterbi.cxx
  compat/fldigi/compat/regex.c
  compat/fldigi/coordinate.cxx
  compat/fldigi/locator.cxx
  compat/fldigi/re.cxx
  compat/fldigi/strutil.cxx
  compat/fldigi/synop.cxx
  compat/fldigi/threads.cxx
  compat/fldigi/timeops.cxx
  compat/picture.cxx
  compat/shim.cxx
  compat/shim_c.cxx
)

# Order matters: the stand-in headers in compat/include come first.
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
target_compile_definitions(simpledigi_modems PUBLIC BUILD_FLDIGI PKGDATADIR="data")
# fldigi's bundled regex.c uses intptr_t and relies on some other header to
# declare it; glibc's headers do not. The file stays as it is.
set_source_files_properties(compat/fldigi/compat/regex.c
  PROPERTIES COMPILE_OPTIONS "-include;stdint.h")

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
  target_link_libraries(simpledigi_modems PUBLIC ws2_32 winmm)   # winmm: timeBeginPeriod in rtty, scamp, fsk
endif()

add_executable(modem_decode tools/modem_decode.cxx tools/hell_ocr.cxx)
target_link_libraries(modem_decode PRIVATE simpledigi_modems)

# SigID over WAV files (TCIdigi's sigid-scan, unmodified): prints hits and candidates as JSON lines.
add_executable(sigid_scan tools/sigid_scan.cxx)
target_link_libraries(sigid_scan PRIVATE simpledigi_modems)

include(CTest)
add_subdirectory(engine)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
