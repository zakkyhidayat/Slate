# Benchmarks

This page has the method and the numbers. Most figures come from UScreen 1.0 to 1.1
on one reference machine, since Slate keeps the same capture and encode path. Slate's
own measurement is below. Every figure is from one machine and one tablet, so other
hardware will differ.

## Slate

One measurement on an Intel Iris Xe laptop (VAAPI) with a Xiaomi tablet at 2560×1600
over USB, with HEVC: **26–28 ms** median from encode to display, about 20 ms of it in
the tablet's decoder. H.264 on the same tablet measured about **427 ms**. The cause is
in the tablet's H.264 path and is not explained yet. 10-bit HEVC stalled in a live run,
so it is not recommended for now.

## UScreen reference setup

## Test configuration

| | |
| --- | --- |
| Date | 2026-08-26 to 2026-08-31 |
| UScreen | 1.0.0 – 1.1.0 |
| Host | Laptop, NVIDIA GeForce RTX 5060 Laptop GPU, Bazzite (Fedora Atomic) with KDE Plasma 6 on Wayland, kernel 7.2 |
| Tablet | Samsung Galaxy Tab S9 Ultra (Snapdragon 8 Gen 2), 2960×1848 @ 90 Hz |
| Link | USB-C cable, adb over USB |
| Stream | 2960×1848, 90 fps target, constant-quality VBR (`quality = 12`, `bitrate` cap 60 Mbps), H.264 NVENC unless stated |
| Desktop content | a mostly static desktop with occasional window movement; bitrate on a static desktop settles around 0.5–4 Mbps |

## How latency is measured

The daemon stamps every encoded frame with a sequence number and starts a
clock. The app hands the sequence number to the decoder as the presentation
timestamp and, when Android's `onFrameRendered` callback fires for that frame,
sends it back over the input socket with the time it spent on the tablet
(arrival → on screen). The daemon then reports, every five seconds:

- **encode→display**: total time from the frame leaving the encoder to being
  on the tablet's screen, on the host's clock. No clock synchronisation is
  needed;
- the tablet's **decode+render** share of that, and the remainder as **wire**.

It does not include capture (compositor → encoder), which the helper reports
separately (`capture→fifo`, typically 8–20 ms at 90 Hz and dominated by
waiting for the next compositor frame).

## Results

### End-to-end, USB

| codec | p50 | p95 | notes |
| --- | --- | --- | --- |
| H.264 (NVENC) | 18–22 ms | 23–31 ms | default |
| HEVC (NVENC) | 15–18 ms | 20–23 ms | tablet has a dedicated low-latency HEVC decoder |
| HEVC Main10 (10-bit) | 16–17 ms | 19–22 ms | no measurable cost over 8-bit |

Split of the ~22 ms H.264 figure: tablet decode+render ≈ 15 ms, USB/adb hop
≈ 5–7 ms, encoder < 1 ms. The tablet's decoder is ~7–8 ms fixed plus ~1.2 ms
per megapixel, which is why `stream_scale = 2` (a quarter of the pixels)
brought p50 from 22 ms to 16 ms at the cost of softer text.

### Host CPU

| encoder path | pipeline CPU (helper + encoder) |
| --- | --- |
| ffmpeg child process (default) | ~190 % of a core |
| in-process libavcodec (`--features inproc-encoder`) | ~97 % |

Latency identical either way; the encoder is not on the critical path.

Capture helper while the output is disabled (tablet unplugged, or graphics-
tablet mode): 96 % of a core before 0.4.0 (a poll loop with a deadline in the
past), 1.6 % after.

With ffmpeg 8 the encoder process was found at ~280 % of a core: the BT.709
tags passed as output options made ffmpeg convert every frame through RGB on
the CPU. Tagging the input instead (1.2.0) brings it to ~12 % at 90 fps.

### Frame rate ceiling of the EVDI capture cycle

The cycle is serial by the driver's design: the compositor renders the
virtual output and copies it out of the GPU into the EVDI framebuffer, the
helper copies that into its own buffer, and only then does the compositor
start the next frame. Measured on the reference laptop at 2960×1848 under
continuous motion (the helper prints both halves every 5 s):

| half of the cycle | 1.1.0 | 1.2.0 |
| --- | --- | --- |
| compositor answers a request | 9–11 ms | 9–11 ms |
| helper copies the frame (`evdi_grab_pixels`) | 6.3–6.7 ms | 4.0–5.0 ms (huge pages) |
| frames delivered at a 90 fps target | 52–57 /s | 58–63 /s |

So native resolution tops out around 60 frames/s on this hardware whatever
the target is, and the compositor's copy is the part nothing on our side can
shorten. `stream_scale` does not help here (it scales after the grab); a
smaller virtual mode does. A capture path that takes the frame from the
compositor as a GPU buffer (PipeWire/dmabuf) would remove both copies and is
on the roadmap.

## Limitations

- One host, one tablet model. The tablet's decoder dominates the budget, so
  other tablets will land elsewhere; a Snapdragon 8 Gen 2 is a fast one.
- The wire figure lumps adb, USB and the app's socket read together.
- "Windows with p95 < 60 ms" is a coarse stutter indicator, not a standard.
- No measurement yet of AMD/Intel VAAPI encoders or of libx264.

Reports with other hardware are welcome as
[compatibility issues](https://github.com/zakkyhidayat/Slate/issues/new?template=compatibility.yml).
The daemon's `Latency encode→display` log line is all it takes.
