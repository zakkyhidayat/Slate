Name:           slate
Version:        1.2.15
Release:        1%{?dist}
Summary:        Android tablet as a USB second display and graphics tablet
License:        GPL-3.0-or-later AND MIT
URL:            https://github.com/zakkyhidayat/slate
Source0:        slate-%{version}-linux-x86_64.tar.gz
BuildArch:      x86_64
Requires:       ffmpeg android-tools qt6-qtbase
# The helper ships with its own libevdi next to it (LGPL, $ORIGIN rpath), so
# only the kernel module is needed from the system. That is packaged on
# openSUSE (evdi) and not on Fedora at all, hence Recommends rather than
# Requires: the package must still install on Fedora, where evdi is built from
# source.
Recommends:     evdi

%description
Turns an Android tablet into a low-latency second monitor for a KDE Wayland
desktop over USB, with touch and stylus forwarded back. Can also act as a
plain graphics tablet for the host's own screen.

%prep
%setup -q -n slate-%{version}

%install
install -Dm755 bin/slate          %{buildroot}%{_bindir}/slate
install -Dm755 bin/slate-gui      %{buildroot}%{_bindir}/slate-gui
install -Dm755 bin/evdi_helper      %{buildroot}%{_libdir}/slate/evdi_helper
install -Dm755 bin/libevdi.so.1.15.0 %{buildroot}%{_libdir}/slate/libevdi.so.1.15.0
ln -sf libevdi.so.1.15.0            %{buildroot}%{_libdir}/slate/libevdi.so.1
install -Dm644 scripts/slate.desktop %{buildroot}%{_datadir}/applications/slate.desktop
install -Dm644 packaging/icons/slate.svg     %{buildroot}%{_datadir}/icons/hicolor/scalable/apps/slate.svg
install -Dm644 packaging/icons/slate-pen.svg %{buildroot}%{_datadir}/icons/hicolor/scalable/apps/slate-pen.svg
install -Dm644 packaging/icons/slate-symbolic.svg     %{buildroot}%{_datadir}/icons/hicolor/symbolic/apps/slate-symbolic.svg
install -Dm644 packaging/icons/slate-pen-symbolic.svg %{buildroot}%{_datadir}/icons/hicolor/symbolic/apps/slate-pen-symbolic.svg
install -Dm644 packaging/slate.service %{buildroot}%{_userunitdir}/slate.service
install -Dm644 packaging/slate-evdi.conf    %{buildroot}%{_modprobedir}/slate-evdi.conf
install -Dm644 packaging/slate-modules.conf %{buildroot}%{_modulesloaddir}/slate.conf
install -Dm644 packaging/60-slate-uinput.rules %{buildroot}%{_udevrulesdir}/60-slate-uinput.rules

%post
# initial_device_count is only read when evdi loads. Reload it so a device
# exists now, not only after the next reboot.
if lsmod | grep -q '^evdi'; then
    modprobe -r evdi 2>/dev/null && modprobe evdi 2>/dev/null || \
        echo "slate: evdi is in use; reboot for the virtual display device to appear."
else
    modprobe evdi 2>/dev/null || true
fi
# Icon caches go by directory mtime; touch the theme so menus pick the
# icon up without a logout.
touch /usr/share/icons/hicolor 2>/dev/null || true
command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -q -t /usr/share/icons/hicolor 2>/dev/null || true
modprobe uinput 2>/dev/null || true
udevadm control --reload 2>/dev/null || true
udevadm trigger --name-match=uinput 2>/dev/null || true

%files
%{_bindir}/slate
%{_bindir}/slate-gui
%{_libdir}/slate/evdi_helper
%{_libdir}/slate/libevdi.so.1
%{_libdir}/slate/libevdi.so.1.15.0
%{_datadir}/applications/slate.desktop
%{_datadir}/icons/hicolor/scalable/apps/slate.svg
%{_datadir}/icons/hicolor/scalable/apps/slate-pen.svg
%{_datadir}/icons/hicolor/symbolic/apps/slate-symbolic.svg
%{_datadir}/icons/hicolor/symbolic/apps/slate-pen-symbolic.svg
%{_userunitdir}/slate.service
%{_modprobedir}/slate-evdi.conf
%{_modulesloaddir}/slate.conf
%{_udevrulesdir}/60-slate-uinput.rules
