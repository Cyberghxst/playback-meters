#!/usr/bin/env bash
# playback-meters (port a Linux) - instalador para Linux Mint / Ubuntu
# Compila desde el código fuente de esta carpeta y deja el binario en ./build
set -euo pipefail

cd "$(dirname "$0")"

echo "== 1/4 Dependencias del sistema =="
sudo apt-get update
sudo apt-get install -y \
    build-essential cmake pkg-config git \
    libpulse-dev libgl1-mesa-dev xorg-dev

echo "== 2/4 Configurando CMake (descarga GLFW, ImGui y kissFFT) =="
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release

echo "== 3/4 Compilando =="
cmake --build build -j"$(nproc)"

echo "== 4/4 Listo =="
echo "Binario:  $(pwd)/build/playback-meters"
echo "Assets:   $(pwd)/build/assets (copiados junto al binario)"
echo
echo "Para correrlo:"
echo "  cd \"$(pwd)/build\" && ./playback-meters"
echo
echo "Captura por defecto: monitor de la salida de audio (lo que escuchas)."
echo "En el menú Audio puedes cambiar de salida (loopback) o usar una entrada."
echo "Requiere PipeWire/PulseAudio corriendo (en Mint viene por defecto)."
