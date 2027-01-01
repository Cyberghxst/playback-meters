# playback-meters — Linux port (Mint)

Port of [yuriassaf1337/playback-meters](https://github.com/yuriassaf1337/playback-meters)
(a MiniMeters clone, MIT license, see `LICENSE`) to run on Linux Mint.
The original is Windows-only: WASAPI capture and MSVC presets.

<p align="center">
  <img src="assets/ex.png" width="550" alt="app">
</p>

## How to build and run on Mint

```bash
bash install_and_compile.sh
cd build && ./playback-meters
```

The script installs dependencies with apt (`build-essential cmake pkg-config git
libpulse-dev libgl1-mesa-dev xorg-dev libwayland-dev wayland-protocols
libxkbcommon-dev`), configures CMake in Release mode (downloading GLFW 3.4,
Dear ImGui v1.91.5 and kissFFT 131.1.0 via FetchContent, same as the original)
and builds. The binary ends up in `build/playback-meters` with `build/assets/`
next to it (JetBrains Mono font).

Requires a PipeWire server with PulseAudio compatibility, or PulseAudio,
running; Linux Mint ships it by default. If there is no audio server, the app
still opens, prints a warning to the terminal and the meters stay idle.

## What changed

- `src/audio/device_enumerator.cpp` — rewritten with libpulse: outputs are
  PulseAudio *sinks* and inputs are *sources* that are not monitors.
  Friendly names come from the device description; the server's default
  sink/source is marked.
- `src/audio/audio_capture.cpp` — rewritten with libpulse (threaded mainloop):
  - Loopback ("what you hear") records the sink *monitor*:
    `"<sink>.monitor"`, or `@DEFAULT_MONITOR@` for the default output.
  - Input records the chosen source (empty = default source).
  - Fixed float32 stereo 48 kHz format; PulseAudio/PipeWire resamples and
    mixes to that format, so the meters always see the same layout.
  - ~10 ms fragments for fast response.
- `src/audio/audio_engine.cpp` — Windows COM initialization removed.
- Interface: `std::wstring` → `std::string` in `device_enumerator.h`,
  `audio_capture.h`, `audio_engine.h` and the device menu in
  `src/app/application.cpp` (`wcstombs` removed). Everything else (meters,
  DSP, GUI, layout) was left untouched.
- `CMakeLists.txt` — executable without `WIN32` on Linux; links `libpulse`
  (pkg-config), OpenGL, Threads, `dl` and `m` instead of `ole32/winmm/dwmapi`;
  MSVC hot-reload block removed. The Windows branch of the CMake file is kept.
- `playback-meters.cpp` already had a `main()` for non-Windows; used as-is.

## Limitations

- Real capture against PipeWire was verified on Linux Mint (meters moving
  with live playback).
- The device list is read at startup; if you plug in USB headphones later,
  restart the app to see them in the menu.
- If the default output changes while capturing, it keeps recording the
  previous monitor until you pick another device in the Audio menu.
- Without a PulseAudio/PipeWire server there is no capture (clear terminal
  warning, no crash).

## features

- **metering modules**: oscilloscope, spectrum, spectrogram, loudness, stereometer, VU meter, waveform
- **PulseAudio/ALSA Audio Capture**: low-latency system audio loopback and input capture
- **real-time visualization**: 60+ FPS smooth rendering with ImGui