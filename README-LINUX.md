# playback-meters — port a Linux (Mint)

Port del repositorio [yuriassaf1337/playback-meters](https://github.com/yuriassaf1337/playback-meters)
(clon de MiniMeters, licencia MIT, ver `LICENSE`) para correr en Linux Mint.
El original es solo Windows: captura con WASAPI y presets MSVC.

## Cómo compilar y correr en Mint

```bash
bash instalar_y_compilar.sh
cd build && ./playback-meters
```

El script instala dependencias con apt (`build-essential cmake pkg-config git
libpulse-dev libgl1-mesa-dev xorg-dev`), configura CMake en Release
(descargando GLFW 3.4, Dear ImGui v1.91.5 y kissFFT 131.1.0 vía FetchContent,
igual que el original) y compila. El binario queda en `build/playback-meters`
con `build/assets/` al lado (fuente JetBrains Mono).

Requiere un servidor PipeWire con compatibilidad PulseAudio o PulseAudio
corriendo; en Linux Mint viene por defecto. Si no hay servidor de audio, la
app abre igual, avisa por terminal y los medidores quedan en reposo.

## Qué se cambió

- `src/audio/device_enumerator.cpp` — reescrito con libpulse: las salidas son
  *sinks* de PulseAudio y las entradas son *sources* que no son monitores.
  Nombres amigables desde la descripción del dispositivo; marca el sink/source
  por defecto del servidor.
- `src/audio/audio_capture.cpp` — reescrito con libpulse (mainloop con hilo):
  - Loopback ("lo que escuchas") graba el *monitor* del sink:
    `"<sink>.monitor"`, o `@DEFAULT_MONITOR@` para la salida por defecto.
  - Entrada graba el source elegido (vacío = source por defecto).
  - Formato fijo float32 estéreo 48 kHz; PulseAudio/PipeWire remuestrea y
    mezcla a ese formato, así los medidores ven siempre el mismo layout.
  - Fragmentos de ~10 ms para respuesta rápida.
- `src/audio/audio_engine.cpp` — fuera la inicialización COM de Windows.
- Interfaz: `std::wstring` → `std::string` en `device_enumerator.h`,
  `audio_capture.h`, `audio_engine.h` y el menú de dispositivos en
  `src/app/application.cpp` (fuera `wcstombs`). El resto (medidores, DSP,
  GUI, layout) no se tocó.
- `CMakeLists.txt` — ejecutable sin `WIN32` en Linux; enlaza `libpulse`
  (pkg-config), OpenGL, Threads, `dl` y `m` en vez de `ole32/winmm/dwmapi`;
  fuera el bloque MSVC de hot-reload. La rama Windows del CMake se conserva.
- `playback-meters.cpp` ya traía un `main()` para no-Windows; se usa tal cual.

## Limitaciones

- Solo se probó compilación y arranque sin servidor de audio en una VM;
  la captura real contra PipeWire debe verificarse en la PC destino
  (menú Audio → debe decir "Capturing" y los medidores deben moverse al
  reproducir algo).
- La lista de dispositivos se lee al arrancar; si conectas audífonos USB
  después, reinicia la app para verlos en el menú.
- Si la salida por defecto cambia mientras captura, sigue grabando el
  monitor anterior hasta que elijas otro dispositivo en el menú Audio.
- Sin servidor PulseAudio/PipeWire no hay captura (aviso claro por terminal,
  sin crash).
