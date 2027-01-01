# F3X MatrixPortal S3 ESP-NOW Receiver

Arduino/PlatformIO firmware for an Adafruit MatrixPortal ESP32-S3 driving a 5x2 chain of 32x32 HUB75 panels (160x64 virtual). It is a passive receiver for the ESP-NOW output plugin of [f3k-timer](https://github.com/paul4477/f3k-timer.git) and shows section type, countdown, round/group/flight and pilot roster.

## Build and run

- Build: `pio run`. Upload: `pio run -t upload -e adafruit_matrixportal_esp32s3 --upload-port COM6`. Monitor: 19200 baud (set in [platformio.ini](platformio.ini)).
- No tests exist (`test/` is empty). Verify by building, then by checking Serial output on hardware.
- `WIFI_BW_HT20` build flag and ESP-NOW channel 4 (`ESPNOW_CHANNEL`) must match the transmitter.

## Architecture

- Everything lives in [src/main.cpp](src/main.cpp): pin map, panel setup, ESP-NOW receive callback (`OnDataRecv`), pilot storage, and all drawing.
- Rendering uses three off-screen `GFXcanvas16` buffers (`canvas_time` 160x46, `canvas_time_type` 56x17, `canvas_group_task` 104x17) blitted to the `VirtualMatrixPanel` at fixed offsets: type (0,0), group/task (56,0), time/roster (0,18).
- Colours use `color444(r,g,b)` with 0-15 per channel.
- Protocol: JSON envelope `{"t": type, "d": data}`. The code currently implements **v1** (`p_def`, `slot_time`, `time_s`, `sect` long text, etc.). The target is **v2**, specified in [ESPNOW_V2_PROTOCOL.md](ESPNOW_V2_PROTOCOL.md) (compact keys, `sc` section codes, receiver self-clocked countdown from `rm`, `p_defs` batches). Follow that document rather than restating it.

## Known pitfalls in the current code

- `OnDataRecv` does JSON parsing, drawing and even `delay(25000)` (after `p_list`) inside the ESP-NOW callback. Callbacks run in the Wi-Fi task context; long work there blocks reception. A v2 self-clocking design needs the callback to only copy/timestamp the packet and the `loop()` to parse and render.
- `rawSerialData[250]` is copied with `memcpy(..., len)` without a length check; v2 packets can reach 235 bytes, and the doc recommends a buffer of at least 251 bytes.
- `pilots[50]` is appended to with no bounds check and never cleared between rosters; v2 requires upsert by `id`.
- Many global `char` buffers (`type`, `slot_time`, `no_fly`, `timeType`, `groupChr`, ...) are unused or shadowed by locals. `timecount` is only reset. `QuickEspNow` in `lib_deps` is unused (code uses `esp_now.h` directly).
- The per-section draw blocks are near-identical copy-paste (label, colour, font, colon dots). Differences are only label text, colour, and a few special cases (`Superfly`, `Waiting` at `0000`, `Announcement`, time-of-day). Prefer a table-driven approach keyed by section when refactoring.
- The `time_s` colon is drawn as two `fillCircle` dots at (80,14) and (80,31) with `setTextSize(2)` and cursor (-5,44); the 4-digit string has no colon. Keep these coordinates when refactoring or layout will break.
- The callback signature `(uint8_t*, uint8_t*, uint8_t)` is cast with `esp_now_recv_cb_t(...)`; this is the pre-IDF5 style. Check the installed framework version before changing it.

## Conventions

- Keep changes to hardware pin/panel configuration (`R1_PIN`..`CLK_PIN`, `FM6126A`, 20 MHz I2S, `PIXEL_COLOR_DEPTH_BITS 3`) out of refactors unless asked.
- Preserve existing on-screen behaviour when tidying: do a behaviour-preserving refactor first, then the v2 protocol update as a separate step.
