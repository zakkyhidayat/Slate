#!/usr/bin/env bash
# Runs inside containers/arch.Containerfile as root. makepkg runs as "builder".
# Builds the package from the release tag named in the PKGBUILD, so the tag must exist.
set -euo pipefail
V="$VERSION"
W="$(mktemp -d)"
cp /src/packaging/arch/PKGBUILD /src/packaging/arch/slate.install "$W/"
sed -i "s/^pkgver=.*/pkgver=$V/" "$W/PKGBUILD"
chown -R builder "$W"
su builder -c "cd '$W' && makepkg -s --noconfirm -f"
mkdir -p /src/dist
cp "$W"/slate-*.pkg.tar.zst /src/dist/
ls -la /src/dist/slate-*.pkg.tar.zst
