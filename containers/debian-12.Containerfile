# Build image for the portable Linux release: tarball, .deb and .rpm.
# Debian 12 has glibc 2.36, so binaries built here run on any newer distro.
#   podman build -t slate-build-debian -f containers/debian-12.Containerfile containers/
FROM docker.io/library/debian:12

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      build-essential pkg-config cmake git curl ca-certificates \
      libdrm-dev qt6-base-dev libgl-dev libx11-dev libxkbcommon-dev \
      dpkg-dev fakeroot rpm \
 && rm -rf /var/lib/apt/lists/*

RUN curl -sSf https://sh.rustup.rs | sh -s -- -y --profile minimal --default-toolchain stable
ENV PATH=/root/.cargo/bin:$PATH
