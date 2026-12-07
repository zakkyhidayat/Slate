# Build image for the Arch package. makepkg refuses to run as root, so the
# build runs as the "builder" user, which may use sudo for makedepends.
#   podman build -t slate-build-arch -f containers/arch.Containerfile containers/
FROM docker.io/library/archlinux:latest

RUN pacman -Syu --noconfirm base-devel git sudo \
 && useradd -m builder \
 && echo 'builder ALL=(ALL) NOPASSWD: ALL' > /etc/sudoers.d/builder \
 && chmod 440 /etc/sudoers.d/builder
