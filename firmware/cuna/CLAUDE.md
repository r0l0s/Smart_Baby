# CLAUDE.md — firmware/cuna (smart crib ESP32)

Firmware for the crib device. The backend rules and the MQTT protocol are in the root CLAUDE.md
(section 6), and the real contract is in backend/src/services/cuna.js and
simulator/src/devices/cuna.js. This firmware REPLACES the simulated crib (simulator/src/devices/cuna.js):
read that file first and reproduce its behaviour on the real hardware. This device is physical, not simulated.

## Board and toolchain
- HiLetgo ESP32-32U (classic ESP32, external antenna), PlatformIO, Arduino framework (C++).
- Board: esp32dev. Upload and monitor port: COM4, 115200 baud.
- Libraries (pin them in platformio.ini): Adafruit "DHT sensor library", PubSubClient, ArduinoJson ^7.
- Wi-Fi/MQTT credentials go in src/secrets.h (gitignored). Commit src/secrets.example.h with placeholders.
- The MQTT broker runs on the laptop (aedes, port 1883). Device code: `cuna-real-01`
  (the simulator uses `cuna-01`; the `-real-` suffix keeps them apart). The backend accepts any code.

## Commands (run from firmware/cuna, in a native Windows terminal, not WSL)
- Build: `pio run`
- Build + upload: `pio run -t upload --upload-port COM4`
- List ports: `pio device list`
- If `pio` is not found, use `C:\Users\Tony\.platformio\penv\Scripts\pio.exe`.
- Do NOT run `pio device monitor` (it never exits). To read the serial output, run
  `C:\Users\Tony\.platformio\penv\Scripts\python.exe tools\leer_serial.py COM4 10`
  (reads 10 s and exits; opening the port resets the board, so boot messages appear).
  Create tools/leer_serial.py with pyserial (open port at 115200, print lines for N seconds) if missing.
- Upload fails with "port busy/access denied" if the VS Code Serial Monitor is open. Ask me to close it.
- I do the physical steps: pressing BOOT if the upload stays on "Connecting...", unplugging the
  external 5 V while USB is plugged in, wiring, and telling you what I see or hear (light, sound).
  After upload, tell me what to observe, then check the serial output.

## Pin map (do not change without asking)
| GPIO | Connected to |
|---|---|
| 27 | Night light: 1 kΩ -> base of KTN2222A NPN (low-side switch). PWM. |
| 25 | Amplifier input (TDA2050 module), DAC output |
| 33 | DHT11 module DATA |
| 32 | PIR motion sensor output |
| 35 | Sound sensor module analog output (AO), input only |

## Hardware facts
- Power: 12 V adapter -> LM317 set to 5 V -> ESP32 5V pin. The TDA2050 amp and the LED plate run from 12 V.
  Unplug the external 5 V before flashing over USB.
- DHT11 and the sound module run from 3V3. The PIR runs from 5 V and its output is about 3.3 V.
- The sensor is a DHT11 (±2 °C, ±5 % RH), not the DHT22 in the architecture document.
  Read it no more than once per 2 s.
- Motion comes from a PIR, not the ADXL345 in the architecture document. It is digital and needs
  about 60 s warm-up after power-up.
- Night light: 12 V -> 1 kΩ -> LED plate -> transistor collector (about 7.8 mA at full power, measured).
  PWM at 1 kHz, 8-bit duty. Platform levels 1, 2, 3 map to duty {26, 90, 255}; "off" is `luz_encendida:false`
  (duty 0). Tune by eye.
- Audio: the ESP32 DAC (GPIO25) plays sounds. The microphone is a cheap analog sound module and may be
  too weak or noisy for clear voice; use push-to-talk. Sounds and two-way audio are mutually exclusive.
- The classic ESP32 DAC and ADC audio paths both use I2S0, so switch between them in code if needed.

## MQTT contract (the backend already implements its side; do not rename anything)
Topics: `dispositivos/cuna-real-01/estado | lecturas | eventos | comandos`. Build them from one CODIGO constant.
JSON keys are snake_case. All timestamps `ts` are ISO-8601 UTC (e.g. `2026-12-02T17:58:00.000Z`).

**estado** (retained, QoS 1). On connect, and after EVERY command or manual change:
`{"tipo":"cuna","online":true,"monitoreo":false,"luz_encendida":false,"luz_nivel":1,"sonido":null,"audio_activo":false}`
`tipo` must be exactly "cuna" or linking fails. Last Will (QoS 1, retained): `{"tipo":"cuna","online":false}`.
The platform waits 3 s for the new estado after light/sound/audio commands, or it reports an error (504).

**comandos** (subscribe QoS 1), JSON `{accion, ...}`:
- `activar_monitoreo`: monitoreo=true, sensors on, empty the motion queue, publish estado.
- `desactivar_monitoreo`: monitoreo=false, sensors off, empty the queue, publish estado.
- `solicitar_datos`: if monitoreo is false, do nothing. Otherwise publish on `lecturas` ONE message:
  `{"lecturas":[{"tipo":"temperatura","valor":22.5,"unidad":"°C","ts":"..."},{"tipo":"humedad","valor":50,"unidad":"%","ts":"..."},{"tipo":"movimiento","valor":1,"ts":"<detection time>"}, ...]}`
  with ALL queued motion detections (one entry each, with the time it happened), then clear the queue.
  The backend asks every 180 s (10 s in demo mode) and once more when monitoring is deactivated.
- `luz`: `{accion:"luz", encendida:bool, nivel:1|2|3}`. Apply, publish estado.
- `sonido`: `{accion:"sonido", sonido:"<id>"|null}`. Ids: cancion_cuna, ruido_blanco, lluvia, olas, latido.
  If audio_activo is true, ignore a request to play. Apply, publish estado.
- `audio`: `{accion:"audio", activo:bool}`. Setting it true sets sonido to null. Apply, publish estado.
  The WebSocket audio channel itself is Increment 2; for now only the state flag.

**eventos** (QoS 0): `{"tipo":"luz","detalle":{"encendida":true,"nivel":2,"origen":"manual"},"ts":"..."}`
Only for manual changes of the light (physical button, if one is added). The backend does not need
other events from the crib.

## Behaviour rules
- Use NTP (pool.ntp.org) and wait for sync before connecting to MQTT, so `ts` values are real.
- While monitoring is active, record each PIR detection with its timestamp in a queue (capped, e.g. 50,
  dropping the oldest), kept even while offline. Size the MQTT buffer (setBufferSize) for the worst case.
- Light, sound and audio commands work even if monitoring is off.
- Never use blocking delay() in the final firmware; use millis() or FreeRTOS tasks. Wi-Fi connection
  must be non-blocking with automatic reconnect (retry MQTT every 5 s).
- Two-way audio over WebSocket is Increment 2. Do not implement it until asked.

## Working rules
- One feature at a time, in this order: LED PWM, DHT11, PIR, Wi-Fi/MQTT, sounds, audio.
- Print clear Serial messages for every step so I can verify the output.
- After each feature, tell me how to test it by hand and what I should see.
- Keep the code simple and readable. I am a beginner in electronics and C++.
