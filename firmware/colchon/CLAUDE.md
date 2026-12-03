# CLAUDE.md — firmware/colchon (smart mattress ESP32)

Firmware for the mattress device. The backend rules and the MQTT protocol are in the root CLAUDE.md
(section 6). The real contract is in backend/src/services/colchon.js and
simulator/src/devices/colchon.js. This firmware REPLACES the simulated mattress: read
simulator/src/devices/colchon.js first and reproduce its behaviour on the real hardware.
This device is physical, not simulated.

## Board and toolchain
- Second HiLetgo ESP32-32U (classic ESP32), separate from the crib board. PlatformIO, Arduino framework (C++).
- Board: esp32dev. Port: COM4 right now, 115200 baud. If both ESP32 boards are plugged in, run
  `pio device list` and use the right port; the crib firmware must never be flashed to this board.
- Libraries (pin them in platformio.ini): one HX711 library (e.g. bogde/HX711), PubSubClient, ArduinoJson ^7.
- Wi-Fi/MQTT credentials go in src/secrets.h (gitignored). Commit src/secrets.example.h with placeholders.
- The MQTT broker runs on the laptop (aedes, port 1883). Device code: `colchon-real-01`
  (the simulator uses `colchon-01`; the `-real-` suffix keeps them apart). The backend accepts any code.

## Commands (run from firmware/colchon, in a native Windows terminal, not WSL)
- Build: `pio run`
- Build + upload: `pio run -t upload --upload-port COM4`
- List ports: `pio device list`
- If `pio` is not found, use `C:\Users\Tony\.platformio\penv\Scripts\pio.exe`.
- Do NOT run `pio device monitor` (it never exits). To read the serial output, run
  `C:\Users\Tony\.platformio\penv\Scripts\python.exe tools\leer_serial.py COM4 10`
  (reads 10 s and exits; opening the port resets the board, so boot messages appear).
  Create tools/leer_serial.py with pyserial (open port at 115200, print lines for N seconds) if missing.
- Upload fails with "port busy/access denied" if the VS Code Serial Monitor is open. Ask me to close it.
- I do the physical steps: pressing BOOT if the upload stays on "Connecting...", wiring, putting weights
  on the mattress, and telling you what I see or hear. After upload, tell me what to do, then check the serial output.

## Pin map (do not change without asking)
| GPIO | Connected to |
|---|---|
| 32 | HX711 DT |
| 33 | HX711 SCK |
| 25 | Buzzer, driven directly through a 220 Ω resistor (no transistor) |
| 3V3 / GND | HX711 VCC / GND |

GPIO34-39 (e.g. 35) are INPUT ONLY and cannot drive the buzzer. Do not use them for outputs.

## Hardware facts
- Four cells from a bathroom scale. Each is a 3-wire half-bridge (red, black, white).
  Measured on one cell: red-black 502 Ω, red-white 502 Ω, black-white 1003 Ω, so RED is the midpoint and
  BLACK/WHITE are the ends. (The other three cells are being verified; assume the same.)
- Wiring to the HX711 (channel A only; B+ and B- unused). Cells C1, C2 = group A; C3, C4 = group B:
  E+ = C1 black + C2 black + C3 white + C4 white; E- = C1 white + C2 white + C3 black + C4 black;
  A+ = C1 red + C2 red; A- = C3 red + C4 red. HX711 header order is E+, E-, A-, A+, B-, B+.
  If one cell moves the reading the opposite way when pressed, swap its black and white; if all go
  negative, swap A+ and A- (or flip the sign in code).
- HX711 runs from 3V3 so DT is 3.3 V. Use gain 128 on channel A. Average several samples per reading.
- The buzzer is a small cylindrical buzzer with unknown type: find out if it is ACTIVE (steady beep with
  a steady high level) or PASSIVE (needs a 2-4 kHz tone, use ledc/tone). Keep the pin current under
  about 15 mA (measure it); raise the resistor if higher. If an active buzzer is silent, swap its leads.
- Power: USB for bench tests; later 5 V on the VIN pin.
- The architecture document is out of date for this device: it says a 2N2222 stage on GPIO18, a summing
  board and 5 V HX711. The real build uses GPIO25 direct drive, bare half-bridge cells and 3.3 V.

## Weight handling (important)
- The backend and simulator expect NET baby weight in kg (the simulator treats an empty mattress as ~0.1 kg).
  The real mattress has its own dead weight, so TARE (zero) the scale when monitoring is activated
  (the user activates it BEFORE placing the baby), then measure the base weight after the countdown.
- Calibrate once with a known weight (e.g. a bag of rice weighed on a kitchen scale): a serial test mode
  that tares, asks me to put the known weight, and prints the calibration factor. Keep the factor as a
  constant in a config header.
- One published weight per second, from the average of several HX711 samples. Round to 2 decimals.
  Clamp negative values to 0. Avoid dividing by zero in the 70 % rule (use a minimum denominator of 0.1 kg).

## MQTT contract (the backend already implements its side; do not rename anything)
Topics: `dispositivos/colchon-real-01/estado | lecturas | eventos | comandos`. Build them from one CODIGO constant.
JSON keys are snake_case. All timestamps `ts` are ISO-8601 UTC (e.g. `2026-12-03T02:28:00.000Z`).

**estado** (retained, QoS 1). On connect, and after EVERY state change:
`{"tipo":"colchon","online":true,"monitoreo":false,"fase":"inactivo","cuenta_hasta":null,"peso_base":null,"alarma":false}`
`fase` is `inactivo | cuenta_regresiva | midiendo`; `cuenta_hasta` is an ISO UTC time (end of the countdown) or null.
`tipo` must be exactly "colchon". Last Will (QoS 1, retained): `{"tipo":"colchon","online":false}`.

**comandos** (subscribe QoS 1), JSON `{accion, ...}`:
- `activar_monitoreo`: if already active, IGNORE it (the backend resends it when the device reconnects).
  Otherwise tare, then monitoreo=true, fase="cuenta_regresiva", cuenta_hasta = now + 30 s, peso_base=null,
  alarma=false, publish estado. During the countdown: no readings and no alarm. After 30 s: base weight =
  averaged net weight; fase="midiendo", cuenta_hasta=null, peso_base=base; publish estado and the event
  `{"tipo":"peso_base","detalle":{"peso_base":4.5},"ts":"..."}`.
- `desactivar_monitoreo`: buzzer off, monitoreo=false, fase="inactivo", cuenta_hasta=null, peso_base=null,
  alarma=false, publish estado.

**lecturas** (QoS 0), once per second ONLY while fase is "midiendo" (also while the alarm sounds):
`{"tipo":"peso","valor":4.52,"unidad":"kg","ts":"..."}`

**Alarm rule** (runs ON THE DEVICE): if |peso - base| / base >= 0.70 in 3 CONSECUTIVE readings, then
alarma=true, buzzer on, publish estado, and publish the event
`{"tipo":"alarma_decremento"|"alarma_incremento","detalle":{"peso":1.2,"peso_base":4.5,"variacion":-73},"ts":"..."}`
(decremento if the weight went down, incremento if up; `variacion` is the integer percent). A single
spike must not trigger it. Once sounding, it stays on until `desactivar_monitoreo`, and stops evaluating.

## Behaviour rules
- The alarm and the countdown run locally and must keep working WITHOUT Wi-Fi or MQTT (RNF-12, DA-6).
  Never turn monitoring off because the connection dropped. If the alarm triggers while offline, publish
  its event once MQTT reconnects.
- Use NTP (pool.ntp.org) and wait for sync before connecting to MQTT, so `ts` values are real.
- Never use blocking delay() in the final firmware; use millis(). Wi-Fi connection must be non-blocking
  with automatic reconnect (retry MQTT every 5 s).
- Build topics from one CODIGO constant; set the MQTT buffer size for the largest message.

## Working rules
- One feature at a time, in this order: (1) raw HX711 reading and the hand test of the four cells,
  (2) tare + calibration with a known weight, (3) buzzer test on GPIO25 (active or passive?),
  (4) local state machine (countdown, base weight, 70 % rule, alarm) controlled from the Serial Monitor,
  (5) Wi-Fi + NTP + MQTT, (6) full contract test against the backend.
- Print clear Serial messages for every step so I can verify the output.
- After each feature, tell me how to test it by hand and what I should see.
- Keep the code simple and readable. I am a beginner in electronics and C++.
