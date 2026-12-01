#!/bin/sh
# Build the settings window in place and start it. Nothing is installed, so no
# sudo is needed. The window still talks to the installed daemon (/usr/bin/uscreen,
# or ~/.local/bin/uscreen if that exists).
set -e
cd "$(dirname "$0")"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build build -j"$(nproc)"
exec ./build/uscreen-gui "$@"
