#!/usr/bin/env bash
# Build every release file into dist/:
#   - Linux, from a Debian 12 container (portable): tarball, .deb, .rpm, PKGBUILD archive
#   - Arch package (optional, --arch): .pkg.tar.zst from an Arch container
#   - Android APK, on the host, because the signing key lives there
#
# Needs podman (preferred) or docker. Usage:
#   scripts/build-release.sh          Debian/Ubuntu/Fedora/openSUSE files
#   scripts/build-release.sh --arch   also the Arch package
set -euo pipefail
cd "$(dirname "$0")/.."
VERSION="$(sed -n 's/^VERSION = //p' Makefile)"

ENGINE="${CONTAINER_ENGINE:-}"
if [ -z "$ENGINE" ]; then
  if command -v podman >/dev/null 2>&1; then ENGINE=podman
  elif command -v docker >/dev/null 2>&1; then ENGINE=docker
  else echo "!! install podman (or docker) first: sudo zypper install podman"; exit 1; fi
fi
echo "container engine: $ENGINE"

# 1. APK, signed with android/keystore.properties (never in a container).
APK_PATH=""
if [ -f android/keystore.properties ]; then
  (cd android && ./gradlew assembleRelease -q)
  APK_PATH="/src/android/app/build/outputs/apk/release/app-release.apk"
  echo "✓ signed APK built"
else
  echo "!! android/keystore.properties is missing: no APK in this release"
fi

# 2. Linux files in the Debian 12 container.
"$ENGINE" build -t slate-build-debian -f containers/debian-12.Containerfile containers/
"$ENGINE" run --rm -v "$PWD:/src:Z" \
  -e VERSION="$VERSION" -e APK_PATH="$APK_PATH" \
  slate-build-debian bash /src/scripts/in-container/debian-build.sh

# 3. Arch package, optional.
if [ "${1:-}" = "--arch" ]; then
  "$ENGINE" build -t slate-build-arch -f containers/arch.Containerfile containers/
  "$ENGINE" run --rm -v "$PWD:/src:Z" -e VERSION="$VERSION" \
    slate-build-arch bash /src/scripts/in-container/arch-build.sh
fi

echo
echo "Release files for $VERSION:"
ls -1 dist/slate-"$VERSION"-linux-x86_64.tar.gz dist/slate_"$VERSION"_amd64.deb \
      dist/slate-"$VERSION"-1.x86_64.rpm dist/slate-"$VERSION"-PKGBUILD.tar.gz 2>/dev/null
[ -n "$APK_PATH" ] && echo "(APK: slate.apk inside the tarball and dist/slate-$VERSION/slate.apk)"
