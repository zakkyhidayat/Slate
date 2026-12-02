# FAQ

**Can an Android tablet be used as a real second monitor on Linux?**
Yes. Slate creates a virtual display through the EVDI kernel module, so the
tablet shows up in your display settings like any other monitor. Windows can
be moved onto it, it has its own resolution and position, and it is not a
mirror.

**Does Slate work over a normal USB cable?**
Yes, over a normal data-capable USB cable (charge-only cables carry no data).
It uses the adb connection that USB debugging provides; no special cable and
no USB tethering.

**Does Slate support Samsung S Pen pressure and tilt?**
Yes: pressure, tilt, the eraser end and the stylus button are all forwarded
to Linux as a real graphics-tablet device, so Krita, GIMP, Blender and the
rest see it as a tablet.

**Does Slate extend the desktop or only mirror the screen?**
It extends. There is also a "graphics tablet" mode in which nothing is
streamed and the pen simply drives your existing screen, like a Wacom Intuos.

**My KDE desktop crashes when the tablet connects.**
Check the KWin version: `kwin_wayland --version`. Unpatched KWin 6.8.2 crashes
the whole desktop when a virtual (EVDI) screen is shown, which is what
Slate's screen is to it ([KDE bug 527984](https://bugs.kde.org/show_bug.cgi?id=527984),
first seen on 6.8.2, 6.8.1 is fine). Distributions have started shipping a
patched 6.8.2 (Arch's `6.8.2-2` has the fix), so update your packages; if
there is no patched build for you yet, go back to 6.8.1. The version number
alone cannot tell the two apart, so `slate doctor` warns on any 6.8.2.

**The resolution I chose on the tablet goes back to the tablet's own.**
Choose it in the tablet's settings panel, under Resolution. The tablet sends
its choice on every connect, so it stays. Native means the tablet's own screen
size, and it follows the tablet if the tablet's screen changes.

**Light pen taps are missed. Can I fix that?**
On some tablets (reported with a Xiaomi Pad 7 and Focus Pen Pro) a very light
tap arrives with no pressure at all, and libinput, which decides when the tip
is down from the pressure, drops it. Slate never reports less than the
smallest pressure while the pen touches. libinput's own threshold for
a tip-down is higher than that, though, so the reporter also lowered it with a
libinput quirk, which made light taps register reliably. It is not installed
automatically, because a quirk file is read by every program that uses
libinput and a mistake in one is not something an app should risk for you.
To try it, add this and log out and in again:

```bash
sudo mkdir -p /etc/libinput
sudo tee -a /etc/libinput/local-overrides.quirks <<'EOF'
[Slate virtual pen contact]
MatchName=Slate Pen*
MatchUdevType=tablet
AttrPressureRange=1:0
EOF
```

It has been confirmed on one setup; tell me how it goes on yours. To undo it,
delete those four lines.

**Does Slate work on Bazzite and KDE Wayland?**
Bazzite on KDE Wayland is the reference setup. KDE on Wayland gets automatic output placement,
input mapping and on-screen-keyboard suppression. Since 1.2.7 Hyprland gets
the output switched on and the input mapped through `hyprctl`, and GNOME
(Wayland) and X11 sessions get the pen and touch mapped from 1.2.8. Other
desktops get the display and the stream; mapping is manual there.

**Can I use two tablets?**
Yes: one screen per EVDI device, so as many tablets as you have EVDI devices and
USB ports (USB 3 or later is best for bandwidth). Slate has been tested with one
real tablet and a loopback stand-in; reports with two real tablets are welcome.

**What latency should I expect?**
One measurement, on an Intel Iris Xe laptop with a 2560×1600 tablet over USB: 26–28 ms median from encode to display, with HEVC. The tablet's decoder is most of it. See [benchmarks.md](benchmarks.md) for the method and the other figures.
