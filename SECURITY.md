# Security

## What Slate does on your machine

- The daemon listens on **loopback only** (127.0.0.1): video on port 8890,
  input on 8891, plus two ports per additional tablet slot. Nothing is exposed
  on the network. The tablet reaches these ports through `adb reverse`.
- Every daemon run generates a **random 256-bit session token**. It is handed
  to the app over adb (on stdin, never on a command line) and a client that
  does not present it first receives no video and cannot inject input. This
  protects against other local processes and other apps on the tablet.
- The capture FIFO and the token live in `$XDG_RUNTIME_DIR/slate/`, a
  per-user directory with mode 0700; both files are 0600.
- **Screen and input data never leave the cable.** They go only between your
  computer and your tablet over USB.
  There is no account, no telemetry and no cloud.
- Slate makes no outbound network connections of its own. Nothing is ever
  downloaded or installed automatically.

## What the installer and packages change on the system

All of it is needed to create a virtual display and inject input as an
unprivileged user; nothing else is touched.

| change | why |
| --- | --- |
| `/etc/modprobe.d/slate-evdi.conf` — `options evdi initial_device_count=2` | two EVDI virtual-display devices exist from boot; creating them later needs root |
| `/etc/modules-load.d/slate.conf` — `evdi`, `uinput` | load both modules at boot |
| `/usr/lib/udev/rules.d/60-slate-uinput.rules` (or `/etc/udev/rules.d/`) | opens `/dev/uinput` to the logged-in seat user via `uaccess`, the same mechanism the desktop uses for keyboards |
| a systemd **user** unit `slate.service` | optional autostart with your session; never a system service, never root |

The daemon itself never runs as root and needs no capabilities.

## How to uninstall completely

```bash
systemctl --user disable --now slate 2>/dev/null
# package installs:
sudo apt remove slate      # or: sudo dnf remove slate / sudo zypper rm slate / sudo pacman -R slate
# script installs:
rm -f ~/.local/bin/slate ~/.local/bin/slate-gui ~/.local/bin/evdi_helper ~/.local/bin/libevdi.so.1*
rm -f ~/.config/systemd/user/slate.service ~/.local/share/applications/slate.desktop
# system changes (both kinds of install):
sudo rm -f /etc/modprobe.d/slate-evdi.conf /etc/modules-load.d/slate.conf /etc/udev/rules.d/60-slate-uinput.rules
# your settings and logs:
rm -rf ~/.config/slate ~/.local/share/slate
```

On the tablet, uninstall the app like any other.

## Reporting a vulnerability

Please do not open a public issue for a security problem. Use GitHub's private
reporting: **Security → Report a vulnerability** on the repository page, or
email the address on the maintainer's GitHub profile. You will get an answer
within a few days; fixes ship as a new release with a note in the changelog.

## Release integrity

Every release includes `SHA256SUMS` for all files. The Android APK is signed
with one key across all releases (SHA-256 of the certificate:
`ee813fed1a89f1b9105af6afb27542b1b945bb2c1882d2a05ec2a9ab5fa8a759`), so an
update that does not install over the previous version was not built by this
project.
