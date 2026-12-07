#!/usr/bin/env bash
# Runs inside containers/arch.Containerfile as root. makepkg runs as "builder".
# Builds the package from the release tag named in the PKGBUILD, so the tag must exist.
#
# evdi-dkms is an AUR package, so makepkg -s cannot install it. The build does not
# need it: libevdi is built from upstream source by the PKGBUILD. Installing the
# official-repo build and runtime deps here, and running makepkg --nodeps, covers
# the rest. Users install evdi-dkms from the AUR as the package declares.
set -euo pipefail
V="$VERSION"
pacman -S --needed --noconfirm cargo cmake gcc pkgconf libdrm ffmpeg android-tools qt6-base

W="$(mktemp -d)"
cp /src/packaging/arch/PKGBUILD /src/packaging/arch/slate.install "$W/"
sed -i "s/^pkgver=.*/pkgver=$V/" "$W/PKGBUILD"
chown -R builder "$W"
su builder -c "cd '$W' && makepkg -f --nodeps --noconfirm"

mkdir -p /src/dist
cp "$W"/slate-*.pkg.tar.zst /src/dist/
ls -la /src/dist/slate-*.pkg.tar.zst
