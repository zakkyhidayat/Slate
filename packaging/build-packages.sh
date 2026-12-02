#!/usr/bin/env bash
# Build the .deb and .rpm from an already-built portable dist tree
# (scripts/build-release.sh). Runs inside the Debian 12 build container,
# which has dpkg-deb and rpmbuild.
set -euo pipefail
cd "$(dirname "$0")/.."
VERSION="$(sed -n 's/^VERSION = //p' Makefile)"
D="dist/slate-$VERSION"
[ -x "$D/bin/slate" ] || { echo "run scripts/build-release.sh first"; exit 1; }

distrobox enter "${SLATE_BUILD_CONTAINER:-slate-build}" -- bash -lc '
  set -e
  cd '"$PWD"'
  V='"$VERSION"'; D='"$D"'

  # ---- .deb ----
  R=dist/deb-root; rm -rf "$R"
  install -Dm755 $D/bin/slate        $R/usr/bin/slate
  install -Dm755 $D/bin/slate-gui    $R/usr/bin/slate-gui
  install -Dm755 $D/bin/evdi_helper    $R/usr/lib/slate/evdi_helper
  install -Dm755 $D/bin/libevdi.so.1.15.0 $R/usr/lib/slate/libevdi.so.1.15.0
  ln -sf libevdi.so.1.15.0 $R/usr/lib/slate/libevdi.so.1
  install -Dm644 scripts/slate.desktop $R/usr/share/applications/slate.desktop
  install -Dm644 packaging/icons/slate.svg     $R/usr/share/icons/hicolor/scalable/apps/slate.svg
  install -Dm644 packaging/icons/slate-pen.svg $R/usr/share/icons/hicolor/scalable/apps/slate-pen.svg
  install -Dm644 packaging/icons/slate-symbolic.svg $R/usr/share/icons/hicolor/symbolic/apps/slate-symbolic.svg
  install -Dm644 packaging/icons/slate-pen-symbolic.svg $R/usr/share/icons/hicolor/symbolic/apps/slate-pen-symbolic.svg
  install -Dm644 packaging/slate.service $R/usr/lib/systemd/user/slate.service
  install -Dm644 packaging/slate-evdi.conf    $R/usr/lib/modprobe.d/slate-evdi.conf
  install -Dm644 packaging/slate-modules.conf $R/usr/lib/modules-load.d/slate.conf
  install -Dm644 packaging/60-slate-uinput.rules $R/usr/lib/udev/rules.d/60-slate-uinput.rules
  mkdir -p $R/DEBIAN
  sed "s/^Version: .*/Version: $V/" packaging/deb/control > $R/DEBIAN/control
  install -m755 packaging/deb/postinst $R/DEBIAN/postinst
  fakeroot dpkg-deb --build --root-owner-group $R dist/slate_${V}_amd64.deb
  dpkg-deb --info dist/slate_${V}_amd64.deb | grep -E "Package|Version|Depends"

  # ---- .rpm ----
  RB=$PWD/dist/rpmbuild; rm -rf $RB; mkdir -p $RB/{SOURCES,SPECS,BUILD,RPMS,SRPMS}
  cp dist/slate-$V-linux-x86_64.tar.gz $RB/SOURCES/
  sed "s/^Version:.*/Version:        $V/" packaging/rpm/slate.spec > $RB/SPECS/slate.spec
  rpmbuild --define "_topdir $RB" --define "_userunitdir /usr/lib/systemd/user" --define "_libdir /usr/lib64" \
           --define "_modprobedir /usr/lib/modprobe.d" --define "_modulesloaddir /usr/lib/modules-load.d" --define "_udevrulesdir /usr/lib/udev/rules.d" \
           -bb $RB/SPECS/slate.spec 2>&1 | grep -E "Wrote|error" 
  cp $RB/RPMS/x86_64/slate-$V-*.rpm dist/
'
# Arch users get the PKGBUILD as a release file too; makepkg needs the
# install script next to it, hence a small archive rather than a bare file.
# pkgver is set here like the deb and rpm versions above: copied as-is, the
# PKGBUILD in 1.1.0 through 1.2.6 still said 1.1.0 and built the old source
# (#21).
A="$(mktemp -d)"
sed "s/^pkgver=.*/pkgver=$VERSION/" packaging/arch/PKGBUILD > "$A/PKGBUILD"
cp packaging/arch/slate.install "$A/"
grep -qx "pkgver=$VERSION" "$A/PKGBUILD" || { echo "!! PKGBUILD has no pkgver line"; exit 1; }
tar -C "$A" -czf "dist/slate-$VERSION-PKGBUILD.tar.gz" PKGBUILD slate.install
rm -rf "$A"

ls -la dist/*.deb dist/*.rpm dist/*PKGBUILD*
