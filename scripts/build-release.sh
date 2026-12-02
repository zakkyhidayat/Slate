#!/usr/bin/env bash
# Build release binaries against an old glibc so they run on any current
# distribution. Built on the developer's own machine they required glibc 2.43
# (slate-gui) and 2.39 (slate), which rules out every Debian and Ubuntu
# release in use. Debian 12 has 2.36, and anything built there runs on
# everything newer.
#
# Needs a distrobox container named "slate-build" made from debian:12 with
# build-essential, pkg-config, libdrm-dev, the X11/Wayland dev packages for
# the GUI, git, dpkg-dev, fakeroot, rpm and rustup.
set -euo pipefail
cd "$(dirname "$0")/.."
CONTAINER="${SLATE_BUILD_CONTAINER:-slate-build}"
VERSION="$(sed -n 's/^VERSION = //p' Makefile)"
EVDI_TAG="v1.15.0"

# distrobox enter reports success whatever the inner command returned, so a
# sentinel file is the only reliable way to know the build actually finished.
rm -f target-deb12/.build-ok
distrobox enter "$CONTAINER" -- bash -lc "
  set -e
  export PATH=\"\$HOME/.cargo/bin:\$PATH\"
  cd '$PWD'
  export CARGO_TARGET_DIR='$PWD/target-deb12'
  cargo build --release --locked --manifest-path host/Cargo.toml
  cmake -S gui-qt -B target-deb12/gui-qt -DCMAKE_BUILD_TYPE=Release
  cmake --build target-deb12/gui-qt --parallel

  # libevdi is not packaged on Debian 12, so the tarball carries its own copy
  # next to the helper, found through an \\\$ORIGIN rpath. It stays a separate
  # shared object (LGPL), replaceable by the user; only the kernel module has
  # to come from the target system.
  [ -d target-deb12/evdi-src ] || git clone -q --depth 1 --branch $EVDI_TAG https://github.com/DisplayLink/evdi target-deb12/evdi-src
  make -s -C target-deb12/evdi-src/library >/dev/null
  gcc -O3 -Ihost/evdi -o target-deb12/evdi_helper host/evdi/evdi_helper.c \\
      -Ltarget-deb12/evdi-src/library -levdi -lpthread -Wl,-rpath,'\$ORIGIN'
  touch target-deb12/.build-ok
"
[ -f target-deb12/.build-ok ] || { echo "!! build inside $CONTAINER failed"; exit 1; }

for b in target-deb12/release/slate target-deb12/gui-qt/slate-gui target-deb12/evdi_helper; do
  need="$(objdump -T "$b" | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1)"
  echo "  $(basename "$b"): needs $need"
  case "$need" in GLIBC_2.3[0-6]|GLIBC_2.[0-2]*|GLIBC_2.[0-9]) ;; *) echo "  !! $b needs $need — not portable"; exit 1;; esac
done

# Same layout as `make dist-local`, from the portable binaries.
D="dist/slate-$VERSION"
rm -rf "$D"; mkdir -p "$D/bin" "$D/scripts" "$D/packaging"
cp target-deb12/release/slate target-deb12/gui-qt/slate-gui target-deb12/evdi_helper "$D/bin/"
cp target-deb12/evdi-src/library/libevdi.so.1.15.0 "$D/bin/"
ln -sf libevdi.so.1.15.0 "$D/bin/libevdi.so.1"
cp scripts/install.sh scripts/slate.desktop scripts/slate.service "$D/scripts/"
cp packaging/slate-evdi.conf packaging/slate-modules.conf packaging/slate.service packaging/60-slate-uinput.rules "$D/packaging/"
mkdir -p "$D/packaging/icons" && cp packaging/icons/slate.svg packaging/icons/slate-pen.svg packaging/icons/slate-symbolic.svg packaging/icons/slate-pen-symbolic.svg "$D/packaging/icons/"
cp README.md "$D/"
( cd android && ./gradlew assembleRelease -q && cp app/build/outputs/apk/release/app-release.apk "../$D/slate.apk" )
tar -C dist -czf "dist/slate-$VERSION-linux-x86_64.tar.gz" "slate-$VERSION"

echo "  helper runpath: $(readelf -d "$D/bin/evdi_helper" | grep -i runpath | grep -oE "\[.*\]")"
echo "✓ dist/slate-$VERSION-linux-x86_64.tar.gz (portable)"
