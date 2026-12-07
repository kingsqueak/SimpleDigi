#!/bin/sh
# Build the Linux packages of SimpleDigi, with simpledigi-engine inside, for
# this machine's architecture. The app is self-contained (no .NET install
# needed) and the engine has its libraries linked in (scripts/build-engine.sh;
# ENGINE_BIN=path uses a ready-built one, ENGINE_DOCKER_IMAGE builds it in an
# older Debian so it runs there too). Run on Debian or Ubuntu; the .rpm and
# Arch packages need fpm (gem install fpm) and are skipped without it.
# The pipeline is SimpleHPSDR's.
#
# Writes dist/simpledigi_<version>-1_<arch>.deb, an .rpm and a .pkg.tar.zst
set -eu
cd "$(dirname "$0")/.."

VERSION=$(sed -n 's:.*<Version>\(.*\)</Version>.*:\1:p' ui/Directory.Build.props)
ARCH=$(dpkg --print-architecture)
case "$ARCH" in
  amd64) RID=linux-x64; LINUX_ARCH=x86_64 ;;
  arm64) RID=linux-arm64; LINUX_ARCH=aarch64 ;;
  *) echo "Unsupported architecture $ARCH" >&2; exit 1 ;;
esac

STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
APP="$STAGE/usr/lib/simpledigi"
mkdir -p "$STAGE/DEBIAN" "$APP/engine" "$STAGE/usr/bin" "$STAGE/usr/share/applications" \
    "$STAGE/usr/share/icons/hicolor/512x512/apps" "$STAGE/usr/share/doc/simpledigi" dist

dotnet publish ui/src/SimpleDigi/SimpleDigi.csproj -c Release -r "$RID" --self-contained true -o "$APP"
find "$APP" -name '*.pdb' -delete

if [ -n "${ENGINE_BIN:-}" ]; then
  install -m 0755 "$ENGINE_BIN" "$APP/engine/simpledigi-engine"
else
  scripts/build-engine.sh "$APP/engine"
fi
[ -x "$APP/engine/simpledigi-engine" ] || { echo "the engine is missing from the package" >&2; exit 1; }

install -m 0644 ui/src/SimpleDigi/Assets/icon.png "$STAGE/usr/share/icons/hicolor/512x512/apps/simpledigi.png"

# Invariant globalization: nothing here is locale-sensitive, and it saves
# depending on a particular ICU version.
cat > "$STAGE/usr/bin/simpledigi" << 'WRAP'
#!/bin/sh
export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
exec /usr/lib/simpledigi/SimpleDigi "$@"
WRAP
chmod 0755 "$STAGE/usr/bin/simpledigi"

cat > "$STAGE/usr/share/applications/simpledigi.desktop" << 'DESKTOP'
[Desktop Entry]
Type=Application
Name=SimpleDigi
GenericName=Digital modes
Comment=Amateur radio digital modes: PSK, RTTY, CW, Olivia, MFSK and more
Exec=simpledigi
Icon=simpledigi
Terminal=false
Categories=HamRadio;Network;
StartupWMClass=SimpleDigi
Keywords=psk;rtty;cw;olivia;mfsk;fldigi;digital;radio;
DESKTOP

cat > "$STAGE/usr/share/doc/simpledigi/copyright" << 'COPYRIGHT'
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: SimpleDigi
Source: https://github.com/kingsqueak/SimpleDigi

Files: *
Copyright: 2026 KC2RGW Chris
License: GPL-3+
 On Debian systems, the full text of the GNU General Public License
 version 3 can be found in /usr/share/common-licenses/GPL-3.

Files: usr/lib/simpledigi/engine/*
Copyright: 1998-2026 Dave Freese (W1HKJ) and the fldigi contributors
 2026 KC2RGW Chris
License: GPL-3+
 The modems are fldigi's. The engine also contains libsndfile (LGPL-2.1+,
 Erik de Castro Lopo and contributors) and libsamplerate (BSD-2-Clause,
 Erik de Castro Lopo), linked statically.
 On Debian systems, the full text of the GNU General Public License
 version 3 can be found in /usr/share/common-licenses/GPL-3.
COPYRIGHT

# Anything a bundled native library can't find on this system.
# liblttng-ust is only for .NET's optional tracing library.
missing=$(find "$APP" -type f \( -name '*.so*' -o -name SimpleDigi -o -name simpledigi-engine \) |
  while read -r f; do LD_LIBRARY_PATH=$(dirname "$f") ldd "$f" 2>/dev/null | sed "s|^|$f: |"; done |
  grep 'not found' | grep -v 'liblttng-ust' | sort -u || true)
[ -z "$missing" ] || { echo "$missing" >&2; echo "make-linux: libraries are missing" >&2; exit 1; }

SIZE=$(du -sk "$STAGE" | cut -f1)
cat > "$STAGE/DEBIAN/control" << CONTROL
Package: simpledigi
Version: ${VERSION}-1
Section: hamradio
Priority: optional
Architecture: ${ARCH}
Installed-Size: ${SIZE}
Depends: libc6, libstdc++6, libgcc-s1, zlib1g, libssl3t64 | libssl3, libx11-6, libice6, libsm6, libfontconfig1, libasound2t64 | libasound2
Maintainer: KC2RGW Chris <2788495+kingsqueak@users.noreply.github.com>
Homepage: https://github.com/kingsqueak/SimpleDigi
Description: Amateur radio digital modes
 PSK, RTTY, CW, Olivia, MFSK, Feld Hell, weather fax and the other modems
 of fldigi, in an engine with a simple interface of its own. Talks to the
 radio over TCI.
CONTROL

dpkg-deb --root-owner-group -Zxz --build "$STAGE" "dist/simpledigi_${VERSION}-1_${ARCH}.deb"

if command -v fpm > /dev/null; then
  rm -rf "$STAGE/DEBIAN"
  fpm_common() {
    fpm -s dir -C "$STAGE" -n simpledigi -v "$VERSION" --iteration 1 -a "$LINUX_ARCH" \
        --license GPL-3.0-or-later --url https://github.com/kingsqueak/SimpleDigi \
        --maintainer "KC2RGW Chris <2788495+kingsqueak@users.noreply.github.com>" \
        --description "Amateur radio digital modes" "$@" usr
  }
  fpm_common -t rpm -p "dist/simpledigi-${VERSION}-1.${LINUX_ARCH}.rpm" \
      -d glibc -d libstdc++ -d libgcc -d zlib -d openssl-libs -d libX11 -d libICE -d libSM -d fontconfig -d alsa-lib
  fpm_common -t pacman -p "dist/simpledigi-${VERSION}-1-${LINUX_ARCH}.pkg.tar.zst" \
      -d glibc -d gcc-libs -d zlib -d openssl -d libx11 -d libice -d libsm -d fontconfig -d alsa-lib
fi
ls -la dist/
