#!/usr/bin/env bash
# Build the Windows program folder: SimpleDigi.exe with simpledigi-engine.exe
# in engine\. The installer (scripts/windows-installer.iss) is made from it.
# Usage: ENGINE_BIN=path/to/simpledigi-engine.exe scripts/make-windows.sh
#   (Git Bash on Windows. The engine is built first, in an MSYS2 UCRT64 shell,
#   by scripts/build-engine.sh: dotnet is not on that shell's path, so the
#   two steps are separate.)
# Output: artifacts/win/SimpleDigi-<version>
#
# win-x64 only. Self-contained (no .NET install needed). Not signed, so
# Windows warns on first run. The pipeline is SimpleHPSDR's.
set -euo pipefail
cd "$(dirname "$0")/.."
rid=win-x64
version=$(sed -n 's:.*<Version>\(.*\)</Version>.*:\1:p' ui/Directory.Build.props | tr -d '\r')
out=artifacts/win
app="$out/SimpleDigi-$version"
: "${ENGINE_BIN:?set ENGINE_BIN to the simpledigi-engine.exe built by scripts/build-engine.sh}"

rm -rf "$app"
mkdir -p "$app/engine"

echo "== app ($rid)"
dotnet publish ui/src/SimpleDigi/SimpleDigi.csproj -c Release -r "$rid" --self-contained true \
  -p:UseAppHost=true -o "$app"
find "$app" -name '*.pdb' -delete

echo "== engine"
cp "$ENGINE_BIN" "$app/engine/simpledigi-engine.exe"
cp COPYING "$app/COPYING.txt"

du -sh "$app"
echo "folder -> $app"
