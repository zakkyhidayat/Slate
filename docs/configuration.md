# Configuration

Everything is in `~/.config/slate/config.toml`. The file is created on first
run; every key is optional and a missing key keeps its default. Values outside
the allowed range are clamped to the nearest allowed one (the daemon logs a
warning). Most of this can also be changed from `slate-gui`, the ⚙ sheet in the tablet app, the tray
icon or CLI flags (flags win over the file). Restart the daemon, or press
**Restart** in `slate-gui`, for a change to take effect.

Resolution, refresh rate, rotation, sharpness and stream detail are set in the
tablet's settings panel. The daemon saves what the tablet sends, and the settings
window only shows them, with a button for KDE's display settings.

| Key | Default | Allowed | What it does |
|---|---|---|---|
| `encoder` | `h264_nvenc` | `h264_nvenc`, `hevc_nvenc`, `h264_vaapi`, `hevc_vaapi`, `libx264`, `libopenh264` | Video encoder. `slate doctor` shows which ones work on this machine; `slate check-encoder -- NAME` tests one without starting the daemon. HEVC is needed for 10-bit. |
| `fps` | `60` | 10–90 | Target frame rate. |
| `bitrate` | `20000` | 1000–60000 (kbps) | Ceiling for bursts. With constant quality it is `quality`, not this, that sets sharpness. |
| `quality` | `18` | 12–32 | Sharpness, set on the tablet. Constant-quality target: lower is sharper and uses more bits. |
| `width`, `height` | `2960`, `1848` | 640–8192, 480–8192 | Size of the virtual display. Only used when `auto_resolution = false`. |
| `auto_resolution` | `true` | | Make the virtual display follow the resolution the tablet reports on every connect. Set `false` to keep your own `width` and `height`. |
| `stream_scale` | `1` | 1–4 | Stream detail, set on the tablet (Full or Half). Integer downscale of the stream only; the desktop keeps its mode. `2` sends a quarter of the pixels: lower decode time, softer text. |
| `ten_bit` | `false` | | HEVC Main10. More precision against banding, not more colour; not HDR. |
| `display_rotation` | `"landscape"` | `landscape`, `portrait`, `auto` | Set on the tablet, and saved here. `auto` follows the tablet's own orientation. An old `inverted` is read as `landscape`. |
| `pen_only` | `false` | | Graphics-tablet mode: nothing is streamed, the pen and touch drive your own screen. Also switchable from the tablet. |
| `pointer_handoff` | `true` | | Leave an ordinary cursor where the pen was lifted. `false` creates no such device; the mouse stays where it was. |
| `vaapi_device` | `""` | a render node | e.g. `/dev/dri/renderD129`. Empty picks the first node that really encodes a frame. |
| `auto_launch_app` | `true` | | Fallback for opening the app at plug-in when the tablet does not answer. Normally the tablet's own "Open app when plugged in" switch decides, and it is read at each plug-in. |
| `tray_icon` | `"system"` | `system`, `dark`, `light`, `original`, `none` | The tray icon style. `none` runs without a tray icon; closing the window then quits Slate. Applies at once. |
| `cosmic_auto_enable` | `true` | | On COSMIC, switch the virtual output on and off with `cosmic-randr`. Set `false` to switch it on yourself in COSMIC's display settings, if the compositor freezes when Slate does it (upstream UScreen issue #57). Read at each plug-in. |
| `video_port`, `input_port` | `8890`, `8891` | | Loopback ports for video and for input/control. Change them only if something else uses these. |

## Per-tablet settings

Each tablet is remembered by its adb serial in a `[tablets.<serial>]` block,
written when it first reports its panel:

```toml
[tablets.R52W10ABCDE]
label = "Galaxy Tab S9 Ultra"
width = 2960
height = 1848
width_mm = 326
height_mm = 209
# optional, only where this tablet should differ from the global values:
fps = 60
bitrate = 20000
quality = 18
stream_scale = 1
```

Size and millimetres let the right display (and the right desktop scale) be
built the moment the tablet is plugged in, instead of after it has answered.

## Security notes

The ports listen on `127.0.0.1` only; the tablet reaches them through
`adb reverse`. The session token is always required; there is no setting for it.
