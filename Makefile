.PHONY: all build build-gui build-helper install clean run android adb edid status stop list dist setup-system publish release-metadata

VERSION = 0.5.0
# Where the system's libevdi lives (openSUSE: /usr/lib64/displaylink).
LIBEVDI_DIR ?= /usr/lib64/displaylink

CARGO = cargo
CC = gcc
ADB = adb
BIN_DIR = ${HOME}/.local/bin
DATA_DIR = ${HOME}/.local/share/slate

all: build

# Generic -O3 (no -march=native): release binaries must run on any x86-64 CPU
build-helper:
	$(CC) -O3 -o host/evdi/evdi_helper host/evdi/evdi_helper.c -L$(LIBEVDI_DIR) -levdi -lpthread -Ihost/evdi
	@echo "✓ EVDI helper: host/evdi/evdi_helper"

# The GUI is Qt 6 (gui-qt/), built with CMake. Needs cmake, g++ and Qt 6 Widgets/Network dev files.
build-gui:
	cmake -S gui-qt -B gui-qt/build -DCMAKE_BUILD_TYPE=Release
	cmake --build gui-qt/build --parallel
	@echo "✓ GUI: gui-qt/build/slate-gui"

build: build-helper build-gui
	$(CARGO) build --release
	@echo "✓ Binaries: $(PWD)/target/release/slate and gui-qt/build/slate-gui"

install: build edid
	mkdir -p $(BIN_DIR) $(DATA_DIR)/edid
	# rm first: cp into a running binary fails with "text file busy"
	rm -f $(BIN_DIR)/slate $(BIN_DIR)/slate-gui $(BIN_DIR)/evdi_helper
	cp target/release/slate $(BIN_DIR)/slate
	cp gui-qt/build/slate-gui $(BIN_DIR)/slate-gui
	cp host/evdi/evdi_helper $(BIN_DIR)/evdi_helper
	cp edid/s9ultra.bin $(DATA_DIR)/edid/
	@echo "✓ Installed to $(BIN_DIR)/slate, $(BIN_DIR)/slate-gui and $(BIN_DIR)/evdi_helper"
	mkdir -p ${HOME}/.local/share/applications
	cp scripts/slate.desktop ${HOME}/.local/share/applications/ 2>/dev/null || true
	mkdir -p ${HOME}/.local/share/icons/hicolor/scalable/apps
	cp packaging/icons/slate.svg packaging/icons/slate-pen.svg ${HOME}/.local/share/icons/hicolor/scalable/apps/ 2>/dev/null || true
	@echo "✓ Desktop entry and icons installed (Slate in the app menu)"
	mkdir -p ${HOME}/.config/systemd/user/ 2>/dev/null || true
	cp scripts/slate.service ${HOME}/.config/systemd/user/ 2>/dev/null || true
	systemctl --user daemon-reload 2>/dev/null || true
	@echo "✓ systemd user service installed"

# One-time system setup (needs sudo): pre-create an EVDI device at boot so
# the daemon never needs root, and load the required modules.
setup-system:
	printf "options evdi initial_device_count=1\nsoftdep evdi pre: i915 xe amdgpu radeon nvidia nouveau\n" | sudo tee /etc/modprobe.d/slate-evdi.conf
	printf "evdi\nuinput\n" | sudo tee /etc/modules-load.d/slate.conf
	sudo modprobe evdi || true
	sudo modprobe uinput || true
	@if [ "$$(cat /sys/devices/evdi/count 2>/dev/null || echo 0)" = "0" ]; then \
		echo 1 | sudo tee /sys/devices/evdi/add; \
	fi
	@echo "✓ System setup done (EVDI device available now and at every boot)"

run: build
	sudo modprobe -q evdi || true
	sudo modprobe -q uinput || true
	./target/release/slate start

adb:
	$(ADB) reverse tcp:8890 tcp:8890
	$(ADB) reverse tcp:8891 tcp:8891
	@echo "✓ ADB ports: 8890 (video), 8891 (input)"

android:
	cd android && ./gradlew assembleDebug --no-daemon
	@echo "✓ APK: android/app/build/outputs/apk/debug/app-debug.apk"

android-install: android
	$(ADB) install -r android/app/build/outputs/apk/debug/app-debug.apk
	@echo "✓ APK installed on device"

edid:
	mkdir -p edid
	python3 scripts/gen-edid.py 2960 1848 60 edid/s9ultra.bin
	@echo "✓ EDID generated: edid/s9ultra.bin"

list:
	./target/release/slate list-displays

status:
	./target/release/slate status

stop:
	./target/release/slate stop

# Release tarball: prebuilt binaries + installer. Upload to GitHub releases
# together with the release APK (android/app/build/outputs/apk/release/).
# Publish a complete release: builds everything, refuses if any of the five
# files is missing, then creates the GitHub release and uploads them all.
# Usage: GH_TOKEN=... make publish NOTES=path/to/notes.md
publish:
	./scripts/publish-release.sh $(NOTES)

# Write VERSION and the release date into the website, llms.txt and
# CITATION.cff. Usage: make release-metadata DATE=2026-09-15 (default: today)
release-metadata:
	./scripts/update-release-metadata.sh $(VERSION) $(or $(DATE),$(shell date +%F))

dist:
	@# Portable binaries (built against Debian 12 glibc) when the build
	@# container exists; otherwise a local build, which only runs on
	@# distributions at least as new as this machine.
	@if distrobox list 2>/dev/null | grep -q ' slate-build '; then \
		./scripts/build-release.sh && ./packaging/build-packages.sh; \
	else \
		echo "!! no slate-build container: building locally (NOT portable — see scripts/build-release.sh)"; \
		$(MAKE) dist-local; \
	fi

dist-local: build
	rm -rf dist/slate-$(VERSION)
	mkdir -p dist/slate-$(VERSION)/bin dist/slate-$(VERSION)/scripts dist/slate-$(VERSION)/packaging
	cp target/release/slate gui-qt/build/slate-gui host/evdi/evdi_helper dist/slate-$(VERSION)/bin/
	cp scripts/install.sh scripts/slate.desktop scripts/slate.service dist/slate-$(VERSION)/scripts/
	cp packaging/slate-evdi.conf packaging/slate-modules.conf packaging/slate.service packaging/60-slate-uinput.rules dist/slate-$(VERSION)/packaging/
	mkdir -p dist/slate-$(VERSION)/packaging/icons && cp packaging/icons/*.svg dist/slate-$(VERSION)/packaging/icons/
	# Relink the helper against the bundled libevdi; a $ORIGIN runpath lets it find the
	# library next to it, so the tarball does not depend on a system path.
	$(CC) -O3 -o host/evdi/evdi_helper host/evdi/evdi_helper.c -L$(LIBEVDI_DIR) -levdi -lpthread -Ihost/evdi -Wl,-rpath,'$$ORIGIN'
	cp host/evdi/evdi_helper dist/slate-$(VERSION)/bin/evdi_helper
	cp -L $(LIBEVDI_DIR)/libevdi.so.1.15.1 dist/slate-$(VERSION)/bin/
	ln -sf libevdi.so.1.15.1 dist/slate-$(VERSION)/bin/libevdi.so.1
	cp README.md dist/slate-$(VERSION)/
	cd android && ./gradlew assembleRelease -q && cp app/build/outputs/apk/release/app-release.apk ../dist/slate-$(VERSION)/slate.apk 2>/dev/null || true
	tar -C dist -czf dist/slate-$(VERSION)-linux-x86_64.tar.gz slate-$(VERSION)
	@echo "✓ Release: dist/slate-$(VERSION)-linux-x86_64.tar.gz"

clean:
	cd host && $(CARGO) clean
	rm -f host/evdi/evdi_helper
	rm -rf dist
	@echo "✓ Cleaned"
