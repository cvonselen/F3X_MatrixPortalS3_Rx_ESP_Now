// Host-side simulator core. Built as a shared library (sim/run.py) that holds the real
// display.cpp, protocol_v2.cpp and pilots.cpp running against a fake HUB75 panel.
// sim/live.py feeds it packets and a clock through ctypes and draws the framebuffer.

#include <Arduino.h>
#include <ESP32-VirtualMatrixPanel-I2S-DMA.h>
#include "../src/display.h"
#include "../src/protocol_v2.h"

// Built without libc++ when using zig (see run.py), so provide the few runtime hooks the firmware code needs
#ifdef SIM_NO_STDLIB
void *operator new(size_t n) { return malloc(n); }
void operator delete(void *p) noexcept { free(p); }
void operator delete(void *p, size_t) noexcept { free(p); }
extern "C" void __cxa_pure_virtual() { abort(); }
#endif

#ifdef _WIN32
#define SIM_API extern "C" __declspec(dllexport)
#else
#define SIM_API extern "C" __attribute__((visibility("default")))
#endif

static uint32_t g_millis = 0;
uint32_t millis() { return g_millis; }

// Same as setup(): brings the display up and draws the splash
SIM_API void sim_init() { displayBegin(); }

// The clock that millis() returns; the caller advances it
SIM_API void sim_set_millis(uint32_t ms) { g_millis = ms; }

// Handles one NUL-terminated JSON packet, as if received by ESP-NOW at rxMs
SIM_API void sim_packet(const char *json, uint32_t rxMs) { protocolProcess(json, rxMs); }

// Same as the tail of loop(): self-clock the countdown, scroll the roster, redraw
SIM_API void sim_tick() { protocolTick(); }

// 160x64 RGB565 framebuffer, row-major
SIM_API const uint16_t *sim_framebuffer_ptr() { return sim_framebuffer(); }
SIM_API int sim_width() { return SIM_WIDTH; }
SIM_API int sim_height() { return SIM_HEIGHT; }

// Bits per colour channel on the real panel
SIM_API int sim_color_depth() { return PIXEL_COLOR_DEPTH_BITS; }
