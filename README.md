# Slate: Android tablet or phone as a USB second monitor for Linux

**Slate turns an Android 8.1+ tablet or phone into a real extended USB display
and a pressure-sensitive graphics tablet for a Linux desktop**, with touch, S Pen
pressure, tilt, eraser and stylus-button support. It uses a direct ADB-over-USB
connection: no Wi-Fi, USB tethering, dummy HDMI plug or cloud account. Screen
and input data never leave the cable.

> **Slate is a fork of [UScreen](https://github.com/majmichu1/UScreen) by
> [majmichu1](https://github.com/majmichu1), used under the MIT license; Slate's own
> changes are GPL-3.0-or-later.** The
> original project, its history and its releases live there. See
> [What is different from UScreen](#what-is-different-from-uscreen) below.

KDE Plasma on Wayland is the target desktop. Slate has **no releases yet**:
[build it from source](#install-from-source).

[Install](#install-from-source)
· [What is different](#what-is-different-from-uscreen)
· [Compatibility](docs/compatibility.md)
· [Benchmarks](docs/benchmarks.md)
· [FAQ](#faq)

## Screenshots

![Slate on the tablet: the settings panel over the PC's screen](docs/screenshots/slate-android.png)

*The tablet app: its settings panel (resolution, rotation, sharpness and more) over the PC's screen.*

![Slate on a tablet held upright, with the desktop in portrait](docs/screenshots/slate-android-portrait.png)

*The same app with the tablet held upright and rotation on Auto: the virtual display becomes portrait, so the desktop stands upright without stretching.*

![The Slate settings window on Linux](docs/screenshots/slate-linux.png)

*The settings window on KDE Plasma.*

## Why Slate?

- **A real second monitor, not a mirror.** A virtual display is created
  through the EVDI kernel module; the tablet appears in your display settings
  and you move windows onto it.
- **Pen that works like a tablet.** Pressure, tilt, eraser and button arrive
  in Linux as a graphics-tablet device — Krita, GIMP and Blender see a tablet.
  A one-tap *graphics tablet* mode uses the pen on your own screen with zero
  display latency.
- **Low latency, measured.** About 22 ms median end-to-end over USB with
  H.264, 15–18 ms with HEVC, on the reference hardware — the
  [numbers and the method](docs/benchmarks.md) are published.
- **Plug in and it works.** The daemon starts with your desktop, finds the
  tablet over adb, launches the app on it and sizes the display to its panel.
- **Private by construction.** Loopback-only ports guarded by a per-session
  token, no telemetry, no account. See [SECURITY.md](SECURITY.md).
- **Honest about its edges.** KDE gets the full automation, other desktops
  get the display and manual mapping.

## What is different from UScreen

Slate keeps UScreen's architecture (an EVDI virtual display, an ffmpeg encoder,
an adb transport, a Qt settings window and an Android app) and changes these
things:

- **A new name everywhere.** The binaries are `slate`, `slate-gui` and
  `slate-daemon`; the Android app id is `com.slate`; the config lives in
  `~/.config/slate`. On first run, an existing `~/.config/uscreen` folder is
  copied across, so settings and the tablet pairing survive. Each tablet slot
  shows up in KDE as **SLE Slate 1**, **SLE Slate 2**, and so on.
- **Stream settings live on the tablet.** Resolution (chosen from the tablet's
  own aspect ratio), rotation (auto, landscape or portrait), sharpness, stream
  detail, bitrate and frame rate are set in the app, each with a short
  explanation. The Linux window no longer repeats them.
- **Portrait and auto rotation.** The virtual display is built at a portrait
  size, so the desktop stands upright without stretching, and *auto* follows how
  the tablet is held.
- **KDE places the screen.** The daemon only enables the virtual output. Where
  it sits, and its scale, are set in KDE's display settings, which the window
  opens with one button.
- **HEVC on Intel and AMD GPUs.** `hevc_vaapi` is available next to
  `h264_vaapi`, including 10-bit (Main10).
- **A smaller settings window.** The window shrinks to its content. There is
  one button: *Start*, *Stop*, or *Restart* when there are changes to a running
  daemon (it checks the encoder and saves first). It is greyed out while a
  tool is missing, and a status icon beside it lists what is installed. The tray icon choice includes *No tray icon*;
  with a tray, closing the window keeps Slate running there and it quits from
  the tray menu. The graphics-tablet switch is no longer in this window (the
  tablet app still has it).
- **A Material 3 lock screen** on the tablet while the computer is locked.

Credit for everything not listed here goes to UScreen and its contributors.

## Install from source

Slate publishes no packages yet. Build it on the machine that will run it.

**1. Linux side.** Needs Rust, Qt 6, ffmpeg, adb (android-tools), the EVDI
kernel module and its headers (`evdi`, `evdi-dkms`, or built from
[DisplayLink/evdi](https://github.com/DisplayLink/evdi)).

```bash
git clone https://github.com/zakkyhidayat/Slate.git && cd Slate
make setup-system   # one time: loads evdi and uinput at boot (asks for sudo)
make install        # builds and installs into ~/.local
```

**2. Android side.** Build the app with the Android SDK and JDK 17 and install
it with USB debugging on:

```bash
make android-install
```

**3. Plug in.** The daemon forwards the ports, launches the app and the tablet
shows up as a monitor. `slate doctor` diagnoses anything that is off. Build and
update both halves together: they share a session token.

[docs/installation.md](docs/installation.md) still describes the packaged
installs from UScreen's releases; treat it as a guide to what the installers
change on the system, not as instructions for Slate packages that do not exist
yet.

## Verified compatibility (UScreen, upstream)

These rows come from UScreen's own testing and external reports; they were not repeated for Slate.

| host | tablet | result |
| --- | --- | --- |
| Bazzite, KDE Plasma 6 Wayland, NVIDIA RTX 5060 | Galaxy Tab S9 Ultra, Android 14 | works — reference setup, all benchmarks |
| Arch Linux, KDE Plasma Wayland | — | works — externally verified on a real system twice: the v1.0.2 installer ([report](https://github.com/majmichu1/UScreen/issues/2#issuecomment-5478643599)) and the v1.1.0 PKGBUILD via `makepkg -si`, with menu entry, tray and settings working out of the box ([report](https://github.com/majmichu1/UScreen/issues/3#issuecomment-5494961262)) |
| Fedora 44, KDE Plasma | Galaxy Tab S9 FE | works — "near perfectly", external report ([discussion #7](https://github.com/majmichu1/UScreen/discussions/7)) |
| Debian 12 · Fedora 42 · openSUSE Tumbleweed | — | packages install and run (container-tested, no tablet) |

Any Android 8.1+ tablet with a hardware H.264 decoder should work — the
display is generated to match the tablet. More in
[docs/compatibility.md](docs/compatibility.md); reports are welcome.

## Performance

UScreen's figures: measured on the reference hardware over USB (2960×1848, 90 fps target,
constant-quality encoding):

| | median | p95 |
| --- | --- | --- |
| H.264, NVENC | 18–22 ms | 23–31 ms |
| HEVC, NVENC | 15–18 ms | 20–23 ms |

**Slate, one measurement.** On an Intel Iris Xe laptop (VAAPI) with a Xiaomi
tablet at 2560×1600 over USB, HEVC measured **26–28 ms** median encode-to-display
(about 20 ms of that in the tablet's decoder). H.264 on the same tablet measured
about **427 ms**; the cause is in the tablet's H.264 path and is not explained
yet. 10-bit HEVC stalled in a live run and is not recommended for now. One
laptop and one tablet is not a benchmark.

The tablet's hardware decoder is most of the budget (~15 ms), the USB hop
5–7 ms, the encoder under 1 ms. Method, CPU figures and limitations in
[docs/benchmarks.md](docs/benchmarks.md).

## Compared with the alternatives

Checked against official project documentation in August 2026; corrections
welcome.

| | Slate | [SuperDisplay](https://superdisplay.app/) | [Weylus](https://github.com/H-M-H/Weylus) | [Sunshine](https://github.com/LizardByte/Sunshine) + Moonlight | [spacedesk](https://www.spacedesk.net/) |
| --- | --- | --- | --- | --- | --- |
| Linux host | **yes** | no (Windows, macOS) | yes | yes | no (Windows) |
| Real extended display | **yes** (EVDI) | yes | needs a separate virtual-display setup | needs an existing or dummy display | yes |
| Direct USB, no tethering | **yes** (adb) | yes | via adb port forward | no (network) | no (network) |
| S Pen pressure | **yes** | yes | yes | partial | partial |
| Tilt, eraser, button | **yes** | yes | pressure/tilt via browser API, no eraser | no | no |
| Hardware video encoding | NVENC / VAAPI / x264 | yes | yes (VAAPI/NVENC) | yes | yes |
| Open source | **GPL-3.0+** | no | AGPL | GPL | no |
| Dummy HDMI plug | **no** | no | sometimes | often | no |

Also current: [MoreSpace](https://morespaceapp.com/) — a Linux host daemon
with an Android app, extended display by default, USB or Wi-Fi, pressure-
sensitive stylus; its documentation does not state tilt or eraser support, the
USB protocol, or a license. [TethrLink](https://github.com/princesavsaviya/TethrLink)
(GPL-3.0) — a real second monitor via GNOME's ScreenCast API, GNOME Wayland
only, over USB tethering, stylus not documented.
[subdisplay](https://github.com/TarikTopalovic/subdisplay) (MIT) — a wrapper
around Sunshine + Moonlight over USB tethering; a dummy plug for a true
extended display, pressure but no tilt.

## Settings

Everything lives in `~/.config/slate/config.toml` and is reachable from
`slate-gui`, the ⚙ sheet in the tablet app, the tray icon, or CLI flags.
Every key, with its default and range, is in [docs/configuration.md](docs/configuration.md).

The tablet sends bitrate and frame-rate changes when you press **Apply**.
An offline change waits until it can be sent; a change already accepted by
the WebSocket is not replayed on reconnect, so it cannot overwrite newer
settings from the computer.

- **Graphics tablet mode** — flip *Graphics tablet* on the tablet: nothing is
  streamed, the pen drives your own screen, zero display latency. Switch back
  the same way; no restart.
- **Touchpad mode** — in the tablet's ⚙: fingers move the pointer like a laptop
  touchpad instead of touching where they land. Tap to click, tap and drag to
  drag, two fingers to scroll, two-finger tap for right click. The pen is
  unchanged. With *Graphics tablet* on as well, nothing is streamed and the
  screen goes dark: the whole tablet is a touchpad, plus the pen on your own
  screen.
- **Position** — set in KDE's display settings. The daemon no longer moves the tablet.
- **Pen and mouse** — `pointer_handoff = false` (or the checkbox in the GUI)
  stops the pen from moving the desktop cursor: pen and touch drive the
  tablet's screen, the mouse stays where it was. On by default, which leaves
  an ordinary cursor where the pen was lifted.
- **Orientation** — in the tablet's ⚙ sheet: rotate automatically with the
  tilt sensor, or pin *camera up* / *camera down*.
- **Codec** — `h264_nvenc` by default because every device decodes it (`hevc_vaapi` and `h264_vaapi` for Intel and AMD GPUs);
  `hevc_nvenc` is sharper at the same bitrate and was faster on the reference
  tablet. `ten_bit` (HEVC Main10) smooths gradient banding — the desktop is
  8-bit, so it adds precision, not colour; it is not HDR.
  Before saving, the GUI tests whether the selected encoder can encode a frame.
  If it cannot, a warning shows the cause and the saved settings and running
  daemon are left unchanged. The same read-only check is available as
  `slate check-encoder -- h264_vaapi`.
- **Stream detail** — set on the tablet (Full or Half). Half sends a quarter of
  the pixels for a ~6 ms lower decode time at the cost of softer text.
- **VAAPI on a laptop with two GPUs** — the daemon picks the first render node
  that really encodes a frame (NVIDIA's cannot, through VAAPI); to choose
  yourself set `vaapi_device = "/dev/dri/renderD129"`. `slate doctor` says
  which node is in use.
- **Black screen in graphics tablet mode** — on by default, in the tablet's ⚙:
  the explanation shows for eight seconds, then the screen goes fully black
  so an OLED panel is not left lit with the same text. Pen and touch still
  work. **Touch input** (same sheet) turns fingers off and leaves the pen.
- **Several tablets** — one screen per EVDI device, as many as there are. Each is
  remembered by its serial in a `[tablets.<serial>]` block: its panel size, so
  the right display is built the moment it is plugged in, and optionally its
  own `fps`, `bitrate`, `quality` or `stream_scale`.

## FAQ

**Does it need Wi-Fi or USB tethering?** No — a normal data-capable USB cable
with USB debugging enabled on the tablet; USB tethering is not needed.

**Is it a mirror or an extension?** An extension; a real monitor in your
display settings. Graphics-tablet mode is a separate, non-display mode.

**Does S Pen pressure and tilt work?** Yes, plus eraser and button, as a
proper tablet device.

**Does it work on Bazzite / KDE Wayland?** That is the reference setup.
Hyprland is handled through `hyprctl` since 1.2.7, and GNOME (Wayland) and X11
get pen and touch mapping from 1.2.8 (not yet confirmed on real hardware).
Other desktops get the display and the stream; mapping is manual there.

**Does it need a dummy HDMI plug?** No.

**Which Android versions?** 8.1 and newer.

**Is anything sent to the cloud?** No. Screen and input data never leave the
cable, and Slate makes no outbound requests of its own.

**How do I uninstall it completely?** [SECURITY.md](SECURITY.md#how-to-uninstall-completely)
lists every file.

More in [docs/faq.md](docs/faq.md).

## Documentation

- [Installation](docs/installation.md) · [Troubleshooting](docs/troubleshooting.md)
- [Architecture and protocol](docs/architecture.md) · [Development, building, releasing](docs/development.md)
- [Configuration](docs/configuration.md) · [Benchmarks](docs/benchmarks.md) · [Compatibility](docs/compatibility.md) · [FAQ](docs/faq.md)
- [Security](SECURITY.md) · [Changelog](CHANGELOG.md)

## Releases

Slate has no releases or release schedule yet. `main` is always buildable
([docs/development.md](docs/development.md)). Update the Linux side and the APK
together; they are versioned as one.

## Roadmap

Inherited from UScreen. Shipped: extended display over USB, S Pen with pressure/tilt/eraser, graphics-
tablet mode switchable from the tablet, plug-and-play with autostart, tray
icon, any-side placement, several tablets, HEVC and 10-bit,
packages for five distribution families, `slate doctor`, measured latency.

Next: **AOA transport** — removing the USB-debugging requirement, the last
step between this and simply plugging a cable in. Input mapping on
GNOME and X11 ([#4](https://github.com/majmichu1/UScreen/issues/4)) is in as of
1.2.8 but waiting for someone to confirm it on a real desktop; then a
**PipeWire/dmabuf capture path**: the EVDI cycle is serial by design (the
compositor copies the frame out of the GPU, then the helper copies it again,
then the compositor renders the next one), which caps native 2960×1848 at
about 60 frames/s on the reference laptop whatever the target; taking the
frame straight from the compositor as a GPU buffer would remove both copies.

Explored: HDR, currently blocked by EVDI providing only 8-bit framebuffers.
Considered, not scheduled: **iPad**. The Linux side would carry over (the
virtual display, the encoder, the input devices), but the transport would
have to move from adb to usbmuxd and the app would have to be rebuilt in
Swift. Since iOS 17.4 the EU's Digital Markets Act allows distribution
outside the App Store, which removes the review step, but not the rest: the
app still has to be notarised by Apple, which needs a paid developer account
and a Mac to build on, and outside the EU it stays App Store only. It is on
the list; it is not next.

## Contributing

Compatibility reports are the most useful thing right now; see
[CONTRIBUTING.md](CONTRIBUTING.md). Issues tagged `good first issue` are
self-contained. Questions and reports go to
[Issues](https://github.com/zakkyhidayat/Slate/issues).

To check configuration delivery and decoder failure recovery against the real Android classes, connect a
device and run `scripts/check-pending-config.sh DEVICE_SERIAL` with JDK 17
and `ANDROID_HOME` set. This builds a debug APK and runs a separate assertion
process on the device; it does not install or launch the app.

## License

Slate is free software under the **GNU General Public License, version 3 or
(at your option) any later version** (GPL-3.0-or-later), see [LICENSE](LICENSE).

Slate is a fork of UScreen, which is MIT-licensed: code inherited from UScreen
stays under the MIT license, whose notice and copyright (c) 2026 majmichu1 are
kept in [LICENSE-UScreen-MIT](LICENSE-UScreen-MIT). Slate's own changes are
copyright (c) 2026 Zakky Hidayat and licensed GPL-3.0-or-later. The MIT license
is compatible with the GPL, so the combined work is distributed under the GPL.

The bundled libevdi client library is LGPL-2.1
from DisplayLink, unmodified — see [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
