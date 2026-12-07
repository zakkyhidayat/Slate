# <img src="packaging/icons/slate.svg" alt="" width="44" align="absmiddle"> Slate

Slate turns an Android tablet or phone into a second monitor for Linux, over one USB
cable. It creates a real extended display, not a mirror, and sends touch and pen back
as input devices. Pressure, tilt and the eraser reach apps such as Krita, GIMP and
Blender as a graphics tablet.

No Wi-Fi, no USB tethering, no dummy HDMI plug and no cloud account. Screen and input
data stay on the cable.

Slate is a fork of [UScreen](https://github.com/majmichu1/UScreen) by majmichu1, under
the MIT license. Slate's own changes are GPL-3.0-or-later. KDE Plasma 6 on Wayland is
the main target. GNOME, Cinnamon, Hyprland, COSMIC, Umbriel and other desktops are
supported in code but not tested on real hardware, except where
[compatibility](docs/compatibility.md) says otherwise.

Website: https://zakkyhidayat.github.io/Slate/
Support the project: https://ko-fi.com/zakkyhidayat

## Screenshots

![Slate on three devices in extended mode: a Galaxy Tab S11, a Lenovo Legion Y700 in portrait and a Galaxy Z Fold8 unfolded](docs/screenshots/devices-hero.png)

![The Slate settings window on a ThinkPad X13 running KDE Plasma](docs/screenshots/mockup-thinkpad-x13.png)

The device frames are drawn. The screens are real screenshots of the tablet app and the settings window.

## Requirements

- Linux with KDE Plasma 6 on Wayland (recommended; other desktops are untested, see [compatibility](docs/compatibility.md))
- An Android 8.1 or newer tablet or phone, with USB debugging turned on
- A USB cable that carries data
- ffmpeg with a hardware H.264 or HEVC encoder (VAAPI or NVENC), or the OpenH264 fallback
- The EVDI kernel module

## Install

Release 0.5.0 is on the [releases page](https://github.com/zakkyhidayat/Slate/releases):
a Linux tarball, the Arch PKGBUILD and the Android APK. The release notes say which
machines the Linux binaries run on.

To build from source instead, install the packages for your distribution first:
[dependencies by distribution](docs/installation.md#dependencies-by-distribution).

```bash
git clone https://github.com/zakkyhidayat/Slate.git && cd Slate
make setup-system     # once: loads evdi and uinput at boot (asks for sudo)
make install          # builds into ~/.local
make android-install  # with the tablet plugged in and USB debugging on
```

Two steps are not in the Makefile yet: a udev rule that lets Slate open `/dev/uinput`,
which the pen and touch need, and the sudo command that installs it. Both are in
[installation.md](docs/installation.md#linux-side).

## Use

1. Start the daemon: `systemctl --user enable --now slate`, `slate start`, or the
   Start button in `slate-gui`.
2. Plug the tablet in. The daemon forwards the ports, opens the app on the tablet and
   adds a monitor.
3. Place the monitor and set its scale in KDE's display settings. The settings window
   has a button that opens them.
4. Set resolution, rotation, sharpness, bitrate and frame rate on the tablet.

If something is off, run `slate doctor`.

On the tablet you can also turn on graphics-tablet mode (the pen draws on your own
screen and nothing is streamed) or touchpad mode (fingers move the pointer like a
laptop touchpad).

## How it works

The computer encodes the screen on the GPU and sends it over ADB on USB. The app
decodes it in hardware and shows it. Touch and pen come back as uinput devices. The
daemon's ports listen on 127.0.0.1 only, and each session needs a token. The design is
in [docs/architecture.md](docs/architecture.md).

One measurement, on an Intel Iris Xe laptop with a 2560×1600 tablet over USB: 26–28 ms
median from encode to display, with HEVC. That is one laptop and one tablet, not a
benchmark. The method and the other figures are in [docs/benchmarks.md](docs/benchmarks.md).

## Settings

Most settings are on the tablet. The rest are in `~/.config/slate/config.toml`; every
key, its default and its range are in [docs/configuration.md](docs/configuration.md).

## FAQ

**Does it need Wi-Fi or USB tethering?** No. It needs a data-capable USB cable and USB
debugging on the tablet.

**Is it a mirror or an extension?** An extension. The tablet is a real monitor in your
display settings. Graphics-tablet mode is separate and does not stream.

**Does the S Pen pressure and tilt work?** Yes, along with the eraser and the button.

**Does it need a dummy HDMI plug?** No.

**Which Android versions?** 8.1 and newer.

**Is anything sent to the cloud?** No. Slate makes no outbound requests of its own.

**How do I uninstall it?** [SECURITY.md](SECURITY.md#how-to-uninstall-completely) lists
every file Slate creates.

More questions: [docs/faq.md](docs/faq.md).

## What changed from UScreen

- **Names.** The binaries are `slate` and `slate-gui`, the Android app id is `com.slate`,
  and the config lives in `~/.config/slate`. On first run, `~/.config/uscreen` is copied
  across, so settings and the tablet pairing survive.
- **Stream settings live on the tablet.** The Linux window does not repeat them.
- **Portrait and auto rotation.** The virtual display is built in portrait, so the
  desktop stands upright without stretching.
- **KDE places the screen.** The daemon only enables the output.
- **HEVC on Intel and AMD.** `hevc_vaapi` is available next to `h264_vaapi`, including
  10-bit (Main10).
- **A smaller settings window.** It has one button (Start, Stop or Restart), and the
  tray icon can be turned off.
- **A lock screen on the tablet** while the computer is locked.

Everything else comes from UScreen and its contributors.

## Status

Working: an extended display over USB, the pen with pressure, tilt and eraser,
graphics-tablet and touchpad modes, plug-in and autostart, the tray icon, several
tablets, HEVC and 10-bit, and `slate doctor`.

Next:

- **AOA transport**, which would remove the USB debugging requirement.
- **A PipeWire/dmabuf capture path.** The current EVDI path copies each frame twice,
  which caps 2960×1848 at about 60 frames per second on the reference laptop.
- **Confirmed pen and touch mapping** on GNOME and X11. It is in the code but has not
  been tested on real hardware.

Not planned yet: HDR, because EVDI gives only 8-bit framebuffers, and an iPad version,
which would need a usbmuxd transport and a Swift app.

## Contributing

Compatibility reports are the most useful contribution. See
[CONTRIBUTING.md](CONTRIBUTING.md). Build and test notes are in
[docs/development.md](docs/development.md).

## Documentation

- [Installation](docs/installation.md) · [Configuration](docs/configuration.md) · [Troubleshooting](docs/troubleshooting.md)
- [Architecture](docs/architecture.md) · [Development](docs/development.md) · [Compatibility](docs/compatibility.md)
- [Benchmarks](docs/benchmarks.md) · [FAQ](docs/faq.md) · [Security](SECURITY.md) · [Changelog](CHANGELOG.md)

## License

Slate's own code is GPL-3.0-or-later, see [LICENSE](LICENSE). Code inherited from
UScreen stays under the MIT license, whose notice is kept in
[LICENSE-UScreen-MIT](LICENSE-UScreen-MIT). The bundled libevdi client library is
LGPL-2.1 from DisplayLink, unmodified; see [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
