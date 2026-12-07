# Compatibility

What Slate has been run on. Three kinds of entry:

- **Tested** by the maintainer on the setup named: Slate 0.5.0 running on real hardware.
- **Built** in a container and inspected, but not installed or run on that distribution.
- **Reported** by someone else. Those reports were filed against UScreen, the project Slate forked, so the version numbers there are UScreen releases. They are kept at the bottom under [Archive](#archive-uscreen-reports).

Please add yours: [open an issue](https://github.com/zakkyhidayat/Slate/issues/new) with the output of `slate doctor`.

## Tested on Slate 0.5.0

| host | desktop | encoder | device | result |
| --- | --- | --- | --- | --- |
| openSUSE Tumbleweed (ThinkPad X13, Intel) | KDE Plasma 6, Wayland | `hevc_vaapi` | Xiaomi tablet, model 25040RP0AG, 2560×1600 | extended display streams over USB; 26–28 ms median encode→display, see [benchmarks.md](benchmarks.md) |
| openSUSE Tumbleweed (ThinkPad X13, Intel) | KDE Plasma 6, Wayland | `hevc_vaapi` | Motorola moto g45 5G (phone) | APK installs, starts and streams; decode about 17 ms per frame. Touch, pen and reconnect not yet checked |

The settings window was also run with the GTK platform theme (`QT_QPA_PLATFORMTHEME=gtk3`)
on the same KDE session: the window opens and lays out as usual.

## Built, not run

Built in the containers from [`containers/`](../containers/) and checked for file
list, dependencies and glibc version. Not installed on the target distribution yet.

| target | file | built in |
| --- | --- | --- |
| Debian 12, Ubuntu (any newer) | `slate_0.5.0_amd64.deb` | Debian 12 container |
| Fedora, openSUSE | `slate-0.5.0-1.x86_64.rpm` | Debian 12 container, from the portable tarball |
| Any distribution | `slate-0.5.0-linux-x86_64.tar.gz` | Debian 12 container, glibc 2.34 or newer |
| Arch | `slate-0.5.0-1-x86_64.pkg.tar.zst` | Arch container; needs `evdi-dkms` from the AUR |

## Desktops

Slate picks the desktop from the environment. The table lists what each path needs
and whether it has been run. Every path except KDE is **not tested** on Slate yet.

| desktop | session | how Slate detects it | tools it needs | output on | pen and touch | status |
| --- | --- | --- | --- | --- | --- | --- |
| KDE Plasma 6 | Wayland | default when the other rules do not match | `kscreen-doctor`, `busctl` | `kscreen-doctor` | mapped automatically over KWin D-Bus | **tested** (above) |
| GNOME | Wayland | `XDG_CURRENT_DESKTOP` contains GNOME, `XDG_SESSION_TYPE=wayland` | `gsettings`, `busctl` | GNOME places the monitor itself | mapped through GNOME's per-device settings | not tested |
| Hyprland | Wayland | `HYPRLAND_INSTANCE_SIGNATURE` is set | `hyprctl` | `hyprctl` | pinned by the daemon | not tested |
| COSMIC | Wayland | `XDG_CURRENT_DESKTOP` contains COSMIC, `cosmic-randr` on PATH | `cosmic-randr` | `cosmic-randr`; `cosmic_auto_enable = false` turns it off | set by hand | not tested |
| Cinnamon | X11 | X11 session, not Plasma, `xrandr` on PATH | `xrandr`, `xinput` | `xrandr` | `xinput map-to-output`, Cinnamon's device settings | not tested |
| XFCE, MATE, other X11 | X11 | same as Cinnamon | `xrandr`, `xinput` | `xrandr` | `xinput map-to-output` | not tested |
| Budgie | Wayland or X11 | usually `XDG_CURRENT_DESKTOP=Budgie:GNOME`, so the GNOME path on Wayland and the X11 path on X11 | as GNOME or X11 | as above | as above | not tested |
| Umbriel (noctalia-dev) | Wayland | not detected | none | by config under `[output.<connector>]` | by config: `map_to_output` under `[input.tablet]` and `[input.touch]` | not tested |
| Sway, niri, other wlroots | Wayland | not detected | none | by hand, in the compositor's config | by hand: assign "Slate Pen" and "Slate Touch" to the Slate output | not tested |

Desktops that are not in the table fall through to the manual row: the stream and the
virtual display still work, and you place the output and assign the input devices
yourself. `slate doctor` shows which path Slate picked.

Umbriel config, as an example (not tested; check the connector name with `umbriel outputs`
while Slate runs):

```toml
# ~/.config/umbriel/config.toml
[output.DVI-I-1]
enabled = true

[input.tablet]
map_to_output = "DVI-I-1"

[input.touch]
map_to_output = "DVI-I-1"
```

On X11 the output name comes from `xrandr`, and the mapping is `xinput map-to-output "Slate Pen" DVI-I-1`.
On GNOME, Settings → Wacom Tablet → Map to Monitor. On KDE, System Settings → Drawing
Tablet → "Slate Pen" → Output, then Touchscreen for "Slate Touch".

**Every desktop** needs the `evdi` kernel module, `adb`, an ffmpeg with a hardware or
software H.264 or HEVC encoder, and the uinput udev rule.

- **NVIDIA** uses NVENC; **AMD/Intel** use VAAPI (`h264_vaapi`); anything can
  fall back to `libx264` on the CPU.
- The evdi kernel module comes from the image (Bazzite, Nobara), the repositories
  (Debian, Ubuntu, openSUSE), the AUR (Arch) or source (Fedora).

## Tablets and phones

Any Android 8.1 or newer device with a hardware H.264 decoder should work. The app
reports its own panel size and the virtual display is generated to match. HEVC is
optional and only worth enabling where `slate doctor` reports a hardware HEVC decoder.

Tested on Slate: see the first table. Reported on UScreen: see [Archive](#archive-uscreen-reports).

## Not supported

- Windows or macOS hosts.
- iPads.
- Android below 8.1.

## Archive: UScreen reports

Filed against UScreen before the fork. Version numbers are UScreen releases. Kept for
reference; Slate has not been re-tested on these setups.

### Host

| distribution | desktop | GPU / encoder | result | source |
| --- | --- | --- | --- | --- |
| Bazzite (Fedora Atomic 42) | KDE Plasma 6, Wayland | NVIDIA RTX 5060 Laptop, `h264_nvenc` / `hevc_nvenc` | works; all measurements in [benchmarks.md](benchmarks.md) | maintainer |
| Arch Linux | KDE Plasma, Wayland | — | works: externally verified on a real system twice. v1.0.2: installed through `install.sh` plus the EVDI initialisation described in the issue; the application connected and ran successfully. v1.1.0: the PKGBUILD via `makepkg -si` with `evdi-dkms` from the AUR, no dependency or path issues; menu entry, tray icon and its Settings entry all work. A bug from that report: input staying on the laptop screen after leaving graphics-tablet mode ([issue #6](https://github.com/majmichu1/UScreen/issues/6)): is fixed in 1.2.0 | [v1.0.2 report](https://github.com/majmichu1/UScreen/issues/2#issuecomment-5478643599), [v1.1.0 PKGBUILD report](https://github.com/majmichu1/UScreen/issues/3#issuecomment-5494961262) |
| KDE Neon (Plasma 6.7.5) | KDE Plasma, Wayland | AMD, `h264_vaapi` | works: touch, pen tilt (1.2.3) and daemon-at-boot with the virtual monitor appearing only while the tablet is attached (1.2.3), all confirmed by the reporter; evdi had to be installed by hand | [issue #9](https://github.com/majmichu1/UScreen/issues/9#issuecomment-5661447326), [#11](https://github.com/majmichu1/UScreen/issues/11) |
| Q4OS 6 (Debian 13) | KDE Plasma 6.2 | — | works on a mainline 6.14 kernel once the evdi module is built from upstream: Debian's `evdi-dkms` 1.14.8 does not build there; the `.deb` installs cleanly since 1.2.3 | [issue #13](https://github.com/majmichu1/UScreen/issues/13) |
| Q4OS 6 (Debian 13) | KDE Plasma 6.3 | AMD 3020e iGPU, `h264_vaapi` | works on a two-core, 3 GB laptop: about 30 s to the first picture and around 150 ms touch-to-screen; usable, not pleasant | [issue #17](https://github.com/majmichu1/UScreen/issues/17) |
| Arch Linux | KDE Plasma 6.7.5, Wayland | Intel Raptor Lake-P iGPU, `h264_vaapi` | works; on a mixed-scale layout the parked mouse cursor lands left of the pen: `pointer_handoff = false` avoids it | [issue #18](https://github.com/majmichu1/UScreen/issues/18) |
| Fedora 44 | KDE Plasma | — | works: "near perfectly" with a Galaxy Tab S9 FE, used for drawing; the one complaint (app locked to a single landscape direction) is being addressed | [discussion #7](https://github.com/majmichu1/UScreen/discussions/7) |
| Debian 12 | — | — | package installs and binaries run; not exercised with a tablet | maintainer, container |
| Fedora 42 | — | — | rpm installs; evdi must be built from source | maintainer, container |
| openSUSE Tumbleweed | — | — | dependencies resolve; not exercised with a tablet | maintainer, container |
| Arch Linux | KDE Plasma 6.7.5, Wayland | AMD Radeon 880M, `h264_vaapi` | works; with a Galaxy Tab A7 latency is high (p50 480 ms) | [issue #22](https://github.com/majmichu1/UScreen/issues/22) |
| Nobara 43 (Fedora) | KDE Plasma 6.6.2, Wayland | NVIDIA RTX 3050 Ti Mobile + AMD Vega, `hevc_nvenc` | works | [issue #23](https://github.com/majmichu1/UScreen/issues/23) |
| Linux Mint 22.3 | Cinnamon (X11) | Intel Lunar Lake | touch lands on the tablet's screen; the pen jumps to the computer screen for an instant when it enters and leaves, under investigation | [issue #24](https://github.com/majmichu1/UScreen/issues/24) |
| Arch Linux (kernel 7.2) | KDE Plasma 6.7.5, Wayland | Intel UHD (i5-10210U), `h264_vaapi` | works on a Fire 7 (9th gen); smooth, some latency | [issue #27](https://github.com/majmichu1/UScreen/issues/27) |
| Ubuntu 26.04.1 LTS | GNOME, Wayland | Intel UHD 620, `libx264` | works with a Galaxy Tab A9+ (1.2.7 and 1.2.8, `.deb`); touch is mapped to the tablet automatically, the pen was not tried | [issue #28](https://github.com/majmichu1/UScreen/issues/28) |
| Fedora 44 | Cinnamon | Intel i5-1245U, `libx264` and `h264_vaapi` | works with a Lenovo Tab4 8 Plus (1.2.12, `.rpm`) | [issue #46](https://github.com/majmichu1/UScreen/issues/46) |
| Omarchy Quarto (Arch) | Hyprland | Intel UHD (Comet Lake-U), `h264_vaapi` | works with a Galaxy Tab S7+ (1.2.14, PKGBUILD) over USB; S Pen works; capture to FIFO p50 16.5 ms | [issue #56](https://github.com/majmichu1/UScreen/issues/56) |
| Ultramarine 44 (Fedora 44) | KDE Plasma, Wayland | Intel Iris Xe (Alder Lake), `h264_vaapi` | works with a Galaxy Tab S10 FE (1.2.14, `.rpm`, evdi 1.15.1 built from source) over USB; pen pressure, tilt, hover and button confirmed; encode→display p50 32.9 ms | [issue #59](https://github.com/majmichu1/UScreen/issues/59) |



### Tablet

| device | Android | stylus | result | source |
| --- | --- | --- | --- | --- |
| Samsung Galaxy Tab S9 Ultra | 14 | S Pen: pressure, tilt, eraser, button | works; HEVC Main10 decodes in hardware | maintainer |
| Samsung Galaxy Tab S9 FE | — | S Pen | works for drawing on a Fedora 44 KDE host | [discussion #7](https://github.com/majmichu1/UScreen/discussions/7) |
| Lenovo Tab K11 | 15 | Lenovo Tab Pen Plus | works on KDE Neon; 60–70 frames/s | [issue #11](https://github.com/majmichu1/UScreen/issues/11) |
| Samsung Galaxy Tab A7 (SM-T505) | 12 | — | works, but decoding is slow: p50 480 ms | [issue #22](https://github.com/majmichu1/UScreen/issues/22) |
| Samsung Galaxy Tab S10 FE+ | 16 | S Pen; the side button works since 1.2.8 | works over HEVC on Nobara KDE | [issue #23](https://github.com/majmichu1/UScreen/issues/23) |
| Samsung Galaxy S26 Ultra (phone) | 16 | — | works on Mint Cinnamon | [issue #24](https://github.com/majmichu1/UScreen/issues/24) |
| Amazon Fire 7 (9th gen) | Fire OS 7 (Android 9) | — | works over micro USB at 60 fps / 20 Mbps; MediaTek MT8163 decoder | [issue #27](https://github.com/majmichu1/UScreen/issues/27) |
| Samsung Galaxy Tab A9+ | 16 | — | works on Ubuntu 26.04 GNOME | [issue #28](https://github.com/majmichu1/UScreen/issues/28) |
| Lenovo Tab4 8 Plus (TB-8704F) | 11 | — | works on Fedora 44 Cinnamon | [issue #46](https://github.com/majmichu1/UScreen/issues/46) |

Any Android 8.1+ device with a hardware H.264 decoder should work: the app
reports its own panel size and the virtual display is generated to match.
HEVC is optional and only worth enabling where `slate doctor` reports a
hardware HEVC decoder.

