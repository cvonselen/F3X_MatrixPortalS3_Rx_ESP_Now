#pragma once
// Host-side stand-in for the HUB75 DMA library. VirtualMatrixPanel draws into a
// 160x64 RGB565 framebuffer that the simulator writes out as an image.

#include <Arduino.h>
#include <Adafruit_GFX.h>
#include "../../src/config.h"

static const int SIM_WIDTH = NUM_COLS * PANEL_RES_X;
static const int SIM_HEIGHT = NUM_ROWS * PANEL_RES_Y;

inline uint16_t *sim_framebuffer()
{
  static uint16_t fb[SIM_WIDTH * SIM_HEIGHT];
  return fb;
}

enum PANEL_CHAIN_TYPE
{
  CHAIN_TOP_LEFT_DOWN,
  CHAIN_TOP_RIGHT_DOWN,
  CHAIN_BOTTOM_LEFT_UP,
  CHAIN_BOTTOM_RIGHT_UP
};

struct HUB75_I2S_CFG
{
  struct i2s_pins
  {
    int r1, g1, b1, r2, g2, b2, a, b, c, d, e, lat, oe, clk;
  };
  enum shift_driver
  {
    SHIFTREG,
    FM6124,
    FM6126A
  };
  enum clk_speed
  {
    HZ_8M,
    HZ_10M,
    HZ_15M,
    HZ_20M
  };

  HUB75_I2S_CFG(int w, int h, int chain, i2s_pins pins) {}

  bool clkphase = true;
  shift_driver driver = SHIFTREG;
  clk_speed i2sspeed = HZ_10M;
};

class MatrixPanel_I2S_DMA
{
public:
  MatrixPanel_I2S_DMA(const HUB75_I2S_CFG &) {}
  bool begin() { return true; }
  void setBrightness8(uint8_t) {}
  void clearScreen() { memset(sim_framebuffer(), 0, sizeof(uint16_t) * SIM_WIDTH * SIM_HEIGHT); }
};

class VirtualMatrixPanel : public Adafruit_GFX
{
public:
  VirtualMatrixPanel(MatrixPanel_I2S_DMA &, int rows, int cols, int resX, int resY, PANEL_CHAIN_TYPE)
      : Adafruit_GFX(cols * resX, rows * resY) {}

  void drawPixel(int16_t x, int16_t y, uint16_t colour) override
  {
    if (x >= 0 && x < SIM_WIDTH && y >= 0 && y < SIM_HEIGHT)
    {
      sim_framebuffer()[y * SIM_WIDTH + x] = colour;
    }
  }

  // Same packing as the real library (RGB565 with 4 bits used per channel)
  uint16_t color444(uint8_t r, uint8_t g, uint8_t b)
  {
    return ((r & 0xF) << 12) | ((g & 0xF) << 7) | ((b & 0xF) << 1);
  }
};
