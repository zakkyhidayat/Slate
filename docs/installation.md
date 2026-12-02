# Installing Slate for Linux

Slate has no packaged releases yet, so you build it on the machine that will use it.
Two halves: the Linux side (the daemon, the settings window and the tray icon) and the
Android app. Build them from the same commit: they share a session token.

## Linux side

1. Install the packages for your distribution. See
   [Dependencies by distribution](#dependencies-by-distribution) below.
2. Set up the system once. This loads the `evdi` and `uinput` modules at boot and
   creates one EVDI device now. It asks for your password.

   ```bash
   make setup-system
   ```

3. Let your login session open `/dev/uinput`. `make setup-system` does not do this, so
   run these two commands once. Without the rule, the pen and touch devices do not start.

   ```bash
   sudo install -Dm644 packaging/60-slate-uinput.rules /etc/udev/rules.d/60-slate-uinput.rules
   sudo udevadm control --reload && sudo udevadm trigger --name-match=uinput
   ```

4. Build and install into your home folder.

   ```bash
   make install
   ```

   If the build stops with `cannot find -levdi`, install the libevdi development
   package: `evdi-devel` on openSUSE, `libevdi-dev` on Debian and Ubuntu.

5. Optional: start Slate with your login session.

   ```bash
   systemctl --user enable --now slate
   ```

## Android side

1. Install the Android SDK and JDK 17 on the computer.
2. On the tablet, turn on USB debugging: Settings → About → tap *Build number*
   seven times → Developer options → USB debugging. Plug it in and accept the
   "Allow USB debugging" prompt the first time.
3. Build and install the app:

   ```bash
   make android-install
   ```

The app needs Android 8.1 or newer.

## Dependencies by distribution

Slate needs these at runtime, whatever the distribution:

- **ffmpeg with a hardware H.264 encoder**: `h264_vaapi` (Intel, AMD) or
  `h264_nvenc` (NVIDIA). `libopenh264` is the software fallback. Check with
  `ffmpeg -hide_banner -encoders | grep -E "vaapi|nvenc|openh264"`.
- **adb** (`android-tools`): talks to the tablet over USB.
- **evdi** kernel module: the virtual display. The helper ships its own copy of
  libevdi, so no distribution needs a libevdi package to run.
- **uinput**: the virtual pen and touch devices.
- **Qt 6 Widgets and Network**, and **libdrm**: the settings window.

Verified means checked on that system, not from memory:

| Distribution | ffmpeg | adb | evdi | Status |
| --- | --- | --- | --- | --- |
| openSUSE Tumbleweed | Packman `ffmpeg` (9.1). The OSS `ffmpeg` is built without `h264_vaapi` and `hevc_vaapi` | `android-tools` (OSS) | `evdi` (OSS) | Verified: Packman's libavcodec has both VAAPI encoders; OSS's does not |
| Fedora | RPM Fusion `ffmpeg`, `--allowerasing` to replace `ffmpeg-free` | `android-tools` | not packaged: build [DisplayLink/evdi](https://github.com/DisplayLink/evdi) | Not verified yet |
| Arch | `ffmpeg` (extra) | `android-tools` | AUR `evdi-dkms` | Not verified yet |
| Debian 12+ / Ubuntu 22.04+ | `ffmpeg` | `adb` | `evdi-dkms` (`libevdi1`, `libevdi-dev` for the helper) | Not verified yet |
| `scripts/install.sh` (run from a checkout) | installs `ffmpeg` and `adb` with the distribution's package manager | same | same | Installs the OSS `ffmpeg` on openSUSE, which lacks VAAPI: see openSUSE above |

Notes:

- The openSUSE row is the one that matters most: a Packman `ffmpeg` is needed
  for Intel or AMD hardware encoding. `scripts/install.sh` does not do this
  yet, so on openSUSE install Packman's ffmpeg first, as above.
- Packman's ffmpeg is a vendor change, so zypper needs `--allow-vendor-change`.
  Its dependencies (`libx264`, `libx265`, `libSvtAv1Enc`, `libvvenc`) come with it.
- Run `slate doctor` after installing: it lists which encoders work on this machine.

If the evdi module from your distribution is too old for your kernel (a mainline
6.14+ kernel on Debian 13, for example), build the current module from upstream
and let dpkg finish:

```bash
sudo apt install dkms git "linux-headers-$(uname -r)"
git clone --depth 1 --branch v1.15.1 https://github.com/DisplayLink/evdi.git
cd evdi/module && sudo make install_dkms && sudo modprobe evdi
```

On openSUSE, libevdi is installed in `/usr/lib64/displaylink`, which the dynamic
loader does not search by default. Add it once, or the helper cannot find it:

```bash
echo /usr/lib64/displaylink | sudo tee /etc/ld.so.conf.d/displaylink.conf
sudo ldconfig
```


## Plug in and use

1. Start the daemon: `systemctl --user enable --now slate`, `slate start` for one
   session, or the *Start* button in `slate-gui`.
2. Plug the USB cable in. The daemon forwards the ports over adb and launches the app
   on the tablet by itself.
3. The tablet appears as a new monitor in your display settings, sized to the tablet's
   own panel. Touch and the pen work on it immediately.

`slate doctor` tells you what is missing if something is.

## What gets changed on the system

- `/etc/modprobe.d/slate-evdi.conf` with `options evdi initial_device_count=1` and a
  `softdep` that loads the GPU driver before `evdi`, from `make setup-system`. To connect more tablets at once, raise the number to match and
  reload evdi or reboot; `slate doctor` tells you when the count is too low.
- `/etc/modules-load.d/slate.conf`, loading `evdi` and `uinput`.
- `/etc/udev/rules.d/60-slate-uinput.rules`, opening `/dev/uinput` to the logged-in user.
- A systemd *user* unit when you enable it. Nothing runs as root.

See [SECURITY.md](../SECURITY.md) for the reasoning and for a complete uninstall.

## Building from source instead

See [development.md](development.md).
