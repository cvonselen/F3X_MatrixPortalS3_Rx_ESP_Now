# F3X MatrixPortal S3 ESP-NOW Receiver

Arduino/PlatformIO firmware for an Adafruit MatrixPortal ESP32-S3 driving a 5x2 chain of 32x32 HUB75 panels (160x64 virtual). It is a passive receiver for the ESP-NOW output plugin of [f3k-timer](https://github.com/paul4477/f3k-timer.git) and shows section type, countdown, round/group/flight and pilot roster.

## Build and run

- Build: `pio run`. Upload: `pio run -t upload -e adafruit_matrixportal_esp32s3 --upload-port COM6`. Monitor: 19200 baud (set in [platformio.ini](platformio.ini)).
- No tests exist (`test/` is empty). Verify by building, then by checking Serial output on hardware. Recent refactors were build-verified only.
- `WIFI_BW_HT20` build flag and ESP-NOW channel 4 (`ESPNOW_CHANNEL`) must match the transmitter.

## Architecture (src/)

- [main.cpp](src/main.cpp): `setup()` and a `loop()` that drains the packet queue.
- [config.h](src/config.h): pin map, panel geometry, ESP-NOW channel.
- [espnow_rx.cpp](src/espnow_rx.cpp): Wi-Fi/ESP-NOW init. The receive callback (IDF5 signature) only copies the packet into a queue; all parsing and drawing happens in `loop()`.
- [protocol_v1.cpp](src/protocol_v1.cpp): JSON envelope `{"t": type, "d": data}` handling for **v1** (`p_def`, `p_list`, `time`). Replace this module for v2, specified in [ESPNOW_V2_PROTOCOL.md](ESPNOW_V2_PROTOCOL.md) (compact keys, `sc` section codes, receiver self-clocked countdown from `rm`, `p_defs` batches). Follow that document rather than restating it.
- [pilots.cpp](src/pilots.cpp): bounded pilot store, upsert by id.
- [display.cpp](src/display.cpp): panel setup and all drawing. Three off-screen `GFXcanvas16` buffers (time 160x46, type 56x17, group/task 104x17) are blitted at fixed offsets: type (0,0), group/task (56,0), time/roster (0,18). Section rendering is table-driven.
- Colours use `color444(r,g,b)` with 0-15 per channel.

## Pitfalls

- Never do slow work (drawing, JSON, delays) in the ESP-NOW callback; it runs in the Wi-Fi task. The 25 s roster hold is a timestamp that makes `time` packets be skipped, not a `delay()`.
- A v2 self-clocked design should keep the callback copy-only; packets can reach 235 bytes, so queue slots must be at least 251 bytes.
- The `time_s` colon is drawn as two `fillCircle` dots at (80,14) and (80,31) with `setTextSize(2)` and cursor (-5,44); the 4-digit string has no colon. Keep these coordinates when changing the layout.
- The v1 task name carries a fixed 13-character prefix that is stripped in `parseTime`.
- The callback signature is `(const esp_now_recv_info_t*, const uint8_t*, int)` (IDF5, espressif32 9.0.0).

## Conventions

- Keep changes to hardware pin/panel configuration (`R1_PIN`..`CLK_PIN`, `FM6126A`, 20 MHz I2S, `PIXEL_COLOR_DEPTH_BITS 3`) out of refactors unless asked.
- Preserve on-screen behaviour when tidying; do behaviour-preserving refactors as separate commits from protocol changes.
- Use bounded string functions (`strlcpy`, `snprintf`) for all packet-derived strings.
- Style: Allman braces, 2-space indent.
