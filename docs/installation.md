# Installing Slate for Linux

Two halves: the Linux side (daemon and GUI, which also has the tray icon) and the Android app. They ship
together in every [release](https://github.com/zakkyhidayat/slate/releases/latest)
and must be updated together — the session token between them needs both.

## Linux side: pick your file

| file | for | command |
| --- | --- | --- |
| `slate_<ver>_amd64.deb` | Debian 12+, Ubuntu 22.04+, Mint, Pop | `sudo apt install ./slate_*.deb` — pulls `evdi-dkms`, `ffmpeg` and `adb` |
| `slate-<ver>-1.x86_64.rpm` | openSUSE Tumbleweed | add Packman and install its ffmpeg first (the OSS one has no VAAPI H.264 encoder), then `sudo zypper install --from packman --allow-vendor-change ffmpeg`, then `sudo zypper install ./slate-*.rpm` — see below |
| `slate-<ver>-1.x86_64.rpm` | Fedora | enable [RPM Fusion](https://rpmfusion.org/Configuration) first (stock Fedora has no `ffmpeg`), then `sudo dnf install --allowerasing ./slate-*.rpm`, then build the evdi module from [DisplayLink/evdi](https://github.com/DisplayLink/evdi) — it is not packaged for Fedora |
| `slate-<ver>-PKGBUILD.tar.gz` | Arch, Manjaro, EndeavourOS, CachyOS | `mkdir slate && tar xf slate-*-PKGBUILD.tar.gz -C slate && cd slate && makepkg -si` (run `makepkg` inside the folder with the `PKGBUILD`, not on the archive) — pulls `evdi-dkms` from the AUR |
| `slate-<ver>-linux-x86_64.tar.gz` | anything else, or Bazzite/Nobara | extract, `./scripts/install.sh` |

Bazzite and Nobara ship the evdi module in the image; the tarball's installer
is the right choice there (it layers `ffmpeg`/`android-tools` with rpm-ostree
if they are missing).

**Debian or Ubuntu on a kernel newer than the distribution's own** (a mainline
6.14+ kernel on Debian 13, say): the packaged `evdi-dkms` 1.14.8 predates
those kernels and fails to build (`'struct drm_driver' has no member named
'date'`), which used to leave the `slate` package unconfigured as well. Build
the current module from upstream instead, then let dpkg finish:

```bash
sudo apt install dkms git "linux-headers-$(uname -r)"
git clone --depth 1 --branch v1.15.1 https://github.com/DisplayLink/evdi.git
cd evdi/module && sudo make install_dkms && sudo modprobe evdi
sudo dpkg --configure -a          # finishes slate's post-install (udev rule, modprobe.d)
```

After a package install, enable the daemon for your login session:

```bash
systemctl --user enable --now slate
```

The tarball installer does this for you and also adds a menu entry.

Verify the checksums if you like: `sha256sum -c SHA256SUMS` next to the
downloaded files.

## Android side

Install `slate.apk` on the tablet (sideloading has to be allowed for your
browser or file manager). Then enable **USB debugging**: Settings → About →
tap *Build number* seven times → Developer options → USB debugging. Accept the
"Allow USB debugging" prompt from your computer the first time you plug in.

Minimum Android version is **8.1**.

## Plug in and use

1. Start the daemon (`systemctl --user enable --now slate`, or `slate
   start` for one session, or the *Start* button in `slate-gui`).
2. Plug the USB cable in. The daemon forwards the ports over adb and launches
   the app on the tablet by itself.
3. The tablet appears as a new monitor in your display settings, sized to the
   tablet's own panel. Touch and the pen work on it immediately.

That's the whole procedure. `slate doctor` tells you what is missing if
something is.

## What gets changed on the system

- `/etc/modprobe.d/slate-evdi.conf` with `options evdi initial_device_count=2`
- `/etc/modules-load.d/slate.conf` loading `evdi` and `uinput`
- a udev rule opening `/dev/uinput` to the logged-in user
- a systemd *user* unit (never a system service, never root)

See [SECURITY.md](../SECURITY.md) for the reasoning and for a complete
uninstall.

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
| Tarball (`scripts/install.sh`) | installs `ffmpeg` and `adb` with the distribution's package manager | same | same | Installs the OSS `ffmpeg` on openSUSE, which lacks VAAPI: see openSUSE above |

Notes:

- The openSUSE row is the one that matters most: a Packman `ffmpeg` is needed
  for Intel or AMD hardware encoding. The tarball installer does not do this
  yet, so on openSUSE install Packman's ffmpeg first, as above.
- Packman's ffmpeg is a vendor change, so zypper needs `--allow-vendor-change`.
  Its dependencies (`libx264`, `libx265`, `libSvtAv1Enc`, `libvvenc`) come with it.
- Run `slate doctor` after installing: it lists which encoders work on this machine.

## Building from source instead

See [development.md](development.md).
