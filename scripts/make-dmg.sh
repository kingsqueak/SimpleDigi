#!/usr/bin/env bash
# Build SimpleDigi.app, with simpledigi-engine inside, and a DMG for macOS.
# Usage: scripts/make-dmg.sh [rid]   (osx-arm64, the default, or osx-x64)
# Output: artifacts/mac/SimpleDigi.app and artifacts/SimpleDigi-<version>-<arch>.dmg
#
# The app is self-contained (no .NET install needed). The engine goes in
# Contents/Resources/engine, where the app looks for it, built by
# scripts/build-engine.sh; ENGINE_BIN=path uses a ready-built one instead.
# Ad-hoc signed, not notarized: the first start needs a right-click, Open.
# The pipeline is SimpleHPSDR's.
set -euo pipefail
cd "$(dirname "$0")/.."
# Homebrew's dotnet bundles its own runtime, linked to Homebrew's brotli, which
# wouldn't run on other Macs. Use Microsoft's when it's installed.
[ -x /usr/local/share/dotnet/dotnet ] && export PATH="/usr/local/share/dotnet:$PATH"
rid="${1:-osx-arm64}"
arch="${rid#osx-}"
case "$arch" in x64) cc_arch=x86_64 ;; *) cc_arch="$arch" ;; esac
version=$(sed -n 's:.*<Version>\(.*\)</Version>.*:\1:p' ui/Directory.Build.props)
out=artifacts/mac
app="$out/SimpleDigi.app"
stage="$out/stage"

rm -rf "$out"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources/engine" "$stage"

echo "== app ($rid)"
dotnet publish ui/src/SimpleDigi/SimpleDigi.csproj -c Release -r "$rid" --self-contained true \
  -p:UseAppHost=true -o "$app/Contents/MacOS"
find "$app/Contents" -name '*.pdb' -delete

echo "== engine ($cc_arch)"
if [ -n "${ENGINE_BIN:-}" ]; then
  cp "$ENGINE_BIN" "$app/Contents/Resources/engine/simpledigi-engine"
else
  scripts/build-engine.sh "$app/Contents/Resources/engine" "$cc_arch"
fi

cp ui/src/SimpleDigi/Assets/AppIcon.icns "$app/Contents/Resources/"
cp COPYING "$app/Contents/Resources/"

cat > "$app/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>SimpleDigi</string>
  <key>CFBundleDisplayName</key><string>SimpleDigi</string>
  <key>CFBundleIdentifier</key><string>com.kc2rgw.simpledigi</string>
  <key>CFBundleExecutable</key><string>SimpleDigi</string>
  <key>CFBundleIconFile</key><string>AppIcon</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$version</string>
  <key>CFBundleVersion</key><string>$version</string>
  <key>LSMinimumSystemVersion</key><string>14.0</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSLocalNetworkUsageDescription</key>
  <string>SimpleDigi talks to your radio's TCI server over the local network.</string>
  <key>NSMicrophoneUsageDescription</key>
  <string>SimpleDigi needs audio input access to receive signals from your radio's sound card.</string>
</dict>
</plist>
PLIST

echo "== check"
scripts/check-mac-bundle.sh "$app"

echo "== sign (ad-hoc)"
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"

echo "== dmg"
ditto "$app" "$stage/SimpleDigi.app"
ln -s /Applications "$stage/Applications"
dmg="artifacts/SimpleDigi-$version-$arch.dmg"
rm -f "$dmg"
hdiutil create -volname "SimpleDigi $version" -srcfolder "$stage" -format UDZO -ov "$dmg" >/dev/null
rm -rf "$stage"
du -sh "$app" "$dmg"
echo "dmg -> $dmg"
