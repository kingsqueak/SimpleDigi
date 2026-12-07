#!/usr/bin/env bash
# Build simpledigi-engine for a package: libsndfile and libsamplerate compiled
# from source and linked statically (CMake option SIMPLEDIGI_PACKAGE), so the
# binary needs nothing a clean machine lacks. The first run downloads the two
# libraries' release sources; CMake checks their SHA-256.
# Usage: scripts/build-engine.sh OUTDIR [arch]
#   macOS    arch is arm64 (default: this machine's) or x86_64; built for macOS 14 and later.
#   Linux    this machine's architecture. ENGINE_DOCKER_IMAGE=debian:bookworm builds
#            inside that image instead, so the binary runs on its glibc and newer.
#   Windows  in an MSYS2 UCRT64 shell: one .exe with no MSYS2 DLL beside it.
# Output: OUTDIR/simpledigi-engine (.exe on Windows), stripped.
set -euo pipefail
cd "$(dirname "$0")/.."
out="${1:?usage: build-engine.sh OUTDIR [arch]}"
arch="${2:-$(uname -m)}"
mkdir -p "$out"

if [ -n "${ENGINE_DOCKER_IMAGE:-}" ]; then
  # The script again, inside the image; the result is handed back to this user.
  # Only the source folder is shared with the image, so it builds into a
  # folder there and the binary is copied to OUTDIR out here (OUTDIR is
  # often under /tmp, which the image does not see).
  inside="build-package-$arch/out"
  docker run --rm -v "$PWD":/src -w /src "$ENGINE_DOCKER_IMAGE" sh -c "
    set -e
    apt-get update -qq
    apt-get install -y -qq --no-install-recommends cmake ninja-build g++ python3 xz-utils ca-certificates binutils libasound2-dev >/dev/null
    scripts/build-engine.sh '$inside' '$arch'
    chown -R $(id -u):$(id -g) build-package-$arch"
  cp "$inside/simpledigi-engine" "$out/simpledigi-engine"
  ls -l "$out/simpledigi-engine"
  exit 0
fi

build="build-package-$arch"
args=(-S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSIMPLEDIGI_PACKAGE=ON)
exe=simpledigi-engine
case "$(uname -s)" in
  Darwin) args+=(-DCMAKE_OSX_ARCHITECTURES="$arch" -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0) ;;
  MINGW*|MSYS*) args+=(-DPython3_FIND_REGISTRY=NEVER); exe=simpledigi-engine.exe ;;
esac
cmake "${args[@]}"
cmake --build "$build" --target simpledigi-engine
cp "$build/engine/$exe" "$out/$exe"
case "$(uname -s)" in
  Darwin) strip -x "$out/$exe" ;;
  *) strip "$out/$exe" ;;
esac

# What it still loads from the system must be the system's own.
case "$(uname -s)" in
  Darwin)
    bad=$(otool -L "$out/$exe" | tail -n +2 | awk '{print $1}' | grep -v -e '^/usr/lib/' -e '^/System/' || true) ;;
  Linux)
    ldd "$out/$exe"
    bad=$(ldd "$out/$exe" | grep -e 'not found' -e libstdc++ -e libgcc -e libsndfile -e libsamplerate || true)
    # Without ALSA, PortAudio is built with no way to a sound card.
    ldd "$out/$exe" | grep -q libasound || { echo "the engine was built without ALSA" >&2; exit 1; }
    echo "newest glibc symbol needed: $(objdump -T "$out/$exe" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1)" ;;
  *)
    # MSYS2's own DLLs are all named lib*.dll.
    objdump -p "$out/$exe" | grep 'DLL Name'
    bad=$(objdump -p "$out/$exe" | grep 'DLL Name' | grep -i 'DLL Name: lib' || true) ;;
esac
if [ -n "$bad" ]; then
  echo "the engine would need libraries that are not part of the system:" >&2
  echo "$bad" >&2
  exit 1
fi
ls -l "$out/$exe"
