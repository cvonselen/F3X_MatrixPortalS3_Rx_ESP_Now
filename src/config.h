#pragma once

// Hardware and radio configuration.

// Must be defined before the HUB75 library header is included.
#define PIXEL_COLOR_DEPTH_BITS 3

#define ESPNOW_CHANNEL 4 // Must match the transmitter

#define PANEL_RES_X 32 // Width in pixels of each individual panel
#define PANEL_RES_Y 32 // Height in pixels of each individual panel
#define NUM_ROWS 2     // Number of rows of panels
#define NUM_COLS 5     // Number of panels per row

#define PANEL_CHAIN (NUM_ROWS * NUM_COLS) // Total number of panels chained together

#define VIRTUAL_MATRIX_CHAIN_TYPE CHAIN_BOTTOM_RIGHT_UP

#define R1_PIN 42
#define G1_PIN 41
#define B1_PIN 40
#define R2_PIN 38
#define G2_PIN 39
#define B2_PIN 37
#define A_PIN 45
#define B_PIN 36
#define C_PIN 48
#define D_PIN 35
#define E_PIN 21
#define LAT_PIN 47
#define OE_PIN 14
#define CLK_PIN 2
