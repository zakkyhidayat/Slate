#!/usr/bin/env bash
# Runs inside containers/debian-12.Containerfile with the repo mounted at /src.
# Produces the portable tarball, the .deb, the .rpm and the PKGBUILD archive in dist/.
# Inputs from the environment: VERSION, and APK_PATH (optional, a signed APK).
set -euo pipefail
cd /src
V="$VERSION"
EVDI_TAG="v1.15.0"
export CARGO_TARGET_DIR=/src/target-deb12
D="dist/slate-$V"

cargo build --release --locked --manifest-path host/Cargo.toml
cmake -S gui-qt -B target-deb12/gui-qt -DCMAKE_BUILD_TYPE=Release
cmake --build target-deb12/gui-qt --parallel

# libevdi is not packaged on Debian 12: build it from the upstream tag, and
# find it next to the helper through an $ORIGIN rpath.
[ -d target-deb12/evdi-src ] || git clone -q --depth 1 --branch "$EVDI_TAG" https://github.com/DisplayLink/evdi target-deb12/evdi-src
make -s -C target-deb12/evdi-src/library >/dev/null
gcc -O3 -Ihost/evdi -o target-deb12/evdi_helper host/evdi/evdi_helper.c \
    -Ltarget-deb12/evdi-src/library -levdi -lpthread -Wl,-rpath,'$ORIGIN'

# The portable check: every binary must need glibc 2.36 or older.
for b in target-deb12/release/slate target-deb12/gui-qt/slate-gui target-deb12/evdi_helper; do
  need="$(objdump -T "$b" | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1)"
  echo "  $(basename "$b"): needs $need"
  case "$need" in GLIBC_2.3[0-6]|GLIBC_2.[0-2]*|GLIBC_2.[0-9]) ;; *) echo "!! $b needs $need: not portable"; exit 1;; esac
done

# ---- tarball: same layout as `make dist-local` ----
rm -rf "$D"; mkdir -p "$D/bin" "$D/scripts" "$D/packaging/icons"
cp target-deb12/release/slate target-deb12/gui-qt/slate-gui target-deb12/evdi_helper "$D/bin/"
cp target-deb12/evdi-src/library/libevdi.so.1.15.0 "$D/bin/"
ln -sf libevdi.so.1.15.0 "$D/bin/libevdi.so.1"
cp scripts/install.sh scripts/slate.desktop scripts/slate.service "$D/scripts/"
cp packaging/slate-evdi.conf packaging/slate-modules.conf packaging/slate.service packaging/60-slate-uinput.rules "$D/packaging/"
cp packaging/icons/*.svg "$D/packaging/icons/"
cp README.md "$D/"
if [ -n "${APK_PATH:-}" ]; then cp "$APK_PATH" "$D/slate.apk"; fi
tar -C dist -czf "dist/slate-$V-linux-x86_64.tar.gz" "slate-$V"
echo "✓ dist/slate-$V-linux-x86_64.tar.gz"

# ---- .deb (Debian and Ubuntu) ----
R=dist/deb-root; rm -rf "$R"
install -Dm755 "$D/bin/slate"        "$R/usr/bin/slate"
install -Dm755 "$D/bin/slate-gui"    "$R/usr/bin/slate-gui"
install -Dm755 "$D/bin/evdi_helper"  "$R/usr/lib/slate/evdi_helper"
cp -a "$D/bin/libevdi.so.1"*         "$R/usr/lib/slate/"
install -Dm644 scripts/slate.desktop "$R/usr/share/applications/slate.desktop"
for f in slate slate-pen; do install -Dm644 "packaging/icons/$f.svg" "$R/usr/share/icons/hicolor/scalable/apps/$f.svg"; done
for f in slate-symbolic slate-pen-symbolic; do install -Dm644 "packaging/icons/$f.svg" "$R/usr/share/icons/hicolor/symbolic/apps/$f.svg"; done
install -Dm644 packaging/slate.service              "$R/usr/lib/systemd/user/slate.service"
install -Dm644 packaging/slate-evdi.conf            "$R/usr/lib/modprobe.d/slate-evdi.conf"
install -Dm644 packaging/slate-modules.conf         "$R/usr/lib/modules-load.d/slate.conf"
install -Dm644 packaging/60-slate-uinput.rules      "$R/usr/lib/udev/rules.d/60-slate-uinput.rules"
mkdir -p "$R/DEBIAN"
sed "s/^Version: .*/Version: $V/" packaging/deb/control > "$R/DEBIAN/control"
install -m755 packaging/deb/postinst "$R/DEBIAN/postinst"
fakeroot dpkg-deb --build --root-owner-group "$R" "dist/slate_${V}_amd64.deb"
dpkg-deb --info "dist/slate_${V}_amd64.deb" | grep -E 'Package|Version|Depends'
echo "✓ dist/slate_${V}_amd64.deb"

# ---- .rpm (Fedora and openSUSE). Built from the portable tarball, so the
# binaries need only the Qt and glibc that the target system already has. ----
RB=$PWD/dist/rpmbuild; rm -rf "$RB"; mkdir -p "$RB"/{SOURCES,SPECS,BUILD,RPMS,SRPMS}
cp "dist/slate-$V-linux-x86_64.tar.gz" "$RB/SOURCES/"
sed "s/^Version:.*/Version:        $V/" packaging/rpm/slate.spec > "$RB/SPECS/slate.spec"
rpmbuild --define "_topdir $RB" --define "_userunitdir /usr/lib/systemd/user" --define "_libdir /usr/lib64" \
         --define "_modprobedir /usr/lib/modprobe.d" --define "_modulesloaddir /usr/lib/modules-load.d" \
         --define "_udevrulesdir /usr/lib/udev/rules.d" --define "dist %{nil}" \
         -bb "$RB/SPECS/slate.spec" > "$RB/build.log" 2>&1 || { tail -20 "$RB/build.log"; exit 1; }
cp "$RB/RPMS/x86_64/slate-$V-1.x86_64.rpm" dist/
echo "✓ dist/slate-$V-1.x86_64.rpm"

# ---- PKGBUILD archive (Arch users build the released tag with it) ----
A="$(mktemp -d)"
sed "s/^pkgver=.*/pkgver=$V/" packaging/arch/PKGBUILD > "$A/PKGBUILD"
cp packaging/arch/slate.install "$A/"
grep -qx "pkgver=$V" "$A/PKGBUILD" || { echo "!! PKGBUILD has no pkgver line"; exit 1; }
tar -C "$A" -czf "dist/slate-$V-PKGBUILD.tar.gz" PKGBUILD slate.install
rm -rf "$A"
echo "✓ dist/slate-$V-PKGBUILD.tar.gz"
