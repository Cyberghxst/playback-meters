#!/usr/bin/env bash
# playback-meters (Linux port) - installer for Linux Mint / Ubuntu
# Builds from the source in this folder and leaves the binary in ./build
set -euo pipefail

cd "$(dirname "$0")"

echo "== 1/4 System dependencies =="
sudo apt-get update
sudo apt-get install -y \
    build-essential cmake pkg-config git \
    libpulse-dev libgl1-mesa-dev xorg-dev \
    libwayland-dev wayland-protocols libxkbcommon-dev

echo "== 2/4 Configuring CMake (downloads GLFW, ImGui and kissFFT) =="
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release

echo "== 3/4 Building =="
cmake --build build -j"$(nproc)"

echo "== 4/4 Done =="
echo "Binary:  $(pwd)/build/playback-meters"
echo "Assets:  $(pwd)/build/assets (copied next to the binary)"
echo
echo "To run it:"
echo "  cd \"$(pwd)/build\" && ./playback-meters"
echo
echo "Default capture: monitor of the audio output (what you hear)."
echo "In the Audio menu you can switch outputs (loopback) or use an input."
echo "Requires PipeWire/PulseAudio running (included by default on Mint)."
