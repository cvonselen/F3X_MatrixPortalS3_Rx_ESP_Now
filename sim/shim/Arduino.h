#pragma once
// Minimal host-side stand-in for Arduino.h, just enough for display.cpp and Adafruit_GFX.

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define PROGMEM
#define radians(deg) ((deg) * 0.017453292519943295)
#define PSTR(s) (s)

typedef bool boolean;
typedef uint8_t byte;

// Avoid clashing with a libc that already provides strlcpy
static inline size_t sim_strlcpy(char *dst, const char *src, size_t size)
{
  size_t len = strlen(src);
  if (size > 0)
  {
    size_t n = len < size - 1 ? len : size - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
  }
  return len;
}
#define strlcpy sim_strlcpy

// The simulator controls the clock; see sim_api.cpp
uint32_t millis();

class __FlashStringHelper;

class String
{
public:
  String(const char *s = "") : _s(s) {}
  const char *c_str() const { return _s; }
  size_t length() const { return strlen(_s); }

private:
  const char *_s;
};

#include "Print.h"

#define HIGH 1
#define LOW 0
#define OUTPUT 1
#define LED_BUILTIN 13
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}

// Serial output is discarded; the simulator reads the device's Serial, it does not emulate it
class SimSerial : public Print
{
public:
  void begin(unsigned long) {}
  size_t write(uint8_t) override { return 1; }
  size_t print(const char *) { return 0; }
  size_t print(int) { return 0; }
  size_t println(const char *) { return 0; }
  size_t println(int) { return 0; }
  size_t println() { return 0; }
};
inline SimSerial Serial;
