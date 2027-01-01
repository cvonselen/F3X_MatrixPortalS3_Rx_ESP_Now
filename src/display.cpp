#include "config.h"
#include <Arduino.h>
#include <ESP32-VirtualMatrixPanel-I2S-DMA.h>
#include <Adafruit_GFX.h>
#include <Fonts/FreeMonoBold18pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include "display.h"

static HUB75_I2S_CFG::i2s_pins _pins = {R1_PIN, G1_PIN, B1_PIN, R2_PIN, G2_PIN, B2_PIN, A_PIN, B_PIN, C_PIN, D_PIN, E_PIN, LAT_PIN, OE_PIN, CLK_PIN};

static MatrixPanel_I2S_DMA *matrix = nullptr;

// Virtual 160x64 display built on top of the physical panel chain
static VirtualMatrixPanel *dma_display = nullptr;

// Off-screen canvases, blitted to the display at fixed offsets
static GFXcanvas16 canvas_time(160, 46);       // Time / pilot roster block at (0,18)
static GFXcanvas16 canvas_time_type(56, 17);   // Section label (Work, Prep, ...) at (0,0)
static GFXcanvas16 canvas_group_task(104, 17); // Round/group/flight and task name at (56,0)

struct Rgb
{
  uint8_t r, g, b; // 0-15 per channel, as used by color444()
};

static const Rgb WHITE = {15, 15, 15};

enum class LabelKind : uint8_t
{
  Text,      // fixed text from SectionStyle::label
  Clock,     // the time as "MM:SS"
  TimeOfDay, // the time string exactly as sent
  None       // blank
};

// How one section type (the "sect" string) is drawn
struct SectionStyle
{
  const char *sect;
  LabelKind labelKind;
  const char *label;  // used when labelKind == Text
  Rgb labelColour;
  const char *splash; // nullptr: draw the countdown; otherwise draw this text instead
  Rgb bodyColour;
};

static const char *SECT_WAITING = "Waiting for next group";

static const SectionStyle SECTIONS[] = {
    {"Superfly", LabelKind::Clock, nullptr, {0, 0, 15}, "Superfly", {15, 15, 0}},
    {"Landing Window", LabelKind::Text, "Land", {15, 15, 0}, nullptr, {15, 15, 0}},
    {"Working Time", LabelKind::Text, "Work ", {0, 15, 0}, nullptr, {0, 15, 0}},
    {"No Fly Time", LabelKind::Text, "NoFly", {15, 0, 0}, nullptr, {15, 0, 0}},
    {"Preparation Time", LabelKind::Text, "Prep", {0, 15, 15}, nullptr, {0, 15, 15}},
    {"Waiting for next group", LabelKind::Text, "Wait ", WHITE, nullptr, {15, 0, 15}},
    {"Announcement in progress", LabelKind::Text, "Speak", WHITE, "Superfly", WHITE},
    {"Test Flying Time", LabelKind::Text, "Test", {15, 15, 7}, nullptr, {15, 15, 7}},
    {"Actual Time HH:MM", LabelKind::TimeOfDay, nullptr, WHITE, "Superfly", WHITE},
};

// "Waiting for next group" at 0000: no label, red countdown
static const SectionStyle WAITING_ZERO = {"", LabelKind::None, nullptr, WHITE, nullptr, {15, 0, 0}};

// Returns nullptr for unknown sections (nothing is drawn)
static const SectionStyle *findSectionStyle(const TimeInfo &t)
{
  if (strcmp(t.sect, SECT_WAITING) == 0 && strcmp(t.timeStr, "0000") == 0)
  {
    return &WAITING_ZERO;
  }
  for (const SectionStyle &s : SECTIONS)
  {
    if (strcmp(t.sect, s.sect) == 0)
    {
      return &s;
    }
  }
  return nullptr;
}

static uint16_t colour(const Rgb &c)
{
  return dma_display->color444(c.r, c.g, c.b);
}

static void blit(GFXcanvas16 &canvas, int x, int y)
{
  dma_display->drawRGBBitmap(x, y, canvas.getBuffer(), canvas.width(), canvas.height());
}

// "Superfly" splash text in the time block
static void drawSplash(const char *text, const Rgb &c)
{
  canvas_time.setFont(&FreeSansBold18pt7b);
  canvas_time.setTextSize(1);
  canvas_time.setTextColor(colour(c));
  canvas_time.fillScreen(0x0000);
  canvas_time.setCursor(8, 30); // Pos. is BASE LINE when using fonts!
  canvas_time.print(text);
  blit(canvas_time, 0, 18);
}

// Countdown digits with the colon drawn as two dots
static void drawClock(const char *timeStr, const Rgb &c)
{
  canvas_time.setFont(&FreeMonoBold18pt7b);
  canvas_time.setTextSize(2);
  canvas_time.setTextColor(colour(c));
  canvas_time.fillScreen(0x0000);
  canvas_time.fillCircle(80, 31, 2, colour(c));
  canvas_time.fillCircle(80, 14, 2, colour(c));
  canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
  canvas_time.print(timeStr);
  blit(canvas_time, 0, 18);
}

static void drawLabel(const char *text, const Rgb &c)
{
  canvas_time_type.fillScreen(0x0000);
  canvas_time_type.setFont(&FreeSansBold9pt7b);
  canvas_time_type.setTextSize(1);
  canvas_time_type.setCursor(1, 14);
  canvas_time_type.setTextColor(colour(c));
  canvas_time_type.print(text);
  blit(canvas_time_type, 0, 0);
}

static void clearLabel()
{
  canvas_time_type.fillScreen(0x0000);
  blit(canvas_time_type, 0, 0);
}

// Section label at (0,0) and time block at (0,18)
static void drawSection(const TimeInfo &t)
{
  const SectionStyle *style = findSectionStyle(t);
  if (style == nullptr)
  {
    return;
  }

  char clockText[6];
  switch (style->labelKind)
  {
  case LabelKind::Text:
    drawLabel(style->label, style->labelColour);
    break;
  case LabelKind::Clock:
    snprintf(clockText, sizeof(clockText), "%c%c:%c%c", t.timeStr[0], t.timeStr[1], t.timeStr[2], t.timeStr[3]);
    drawLabel(clockText, style->labelColour);
    break;
  case LabelKind::TimeOfDay:
    drawLabel(t.timeOfDay, style->labelColour);
    break;
  case LabelKind::None:
    clearLabel();
    break;
  }

  if (style->splash != nullptr)
  {
    drawSplash(style->splash, style->bodyColour);
  }
  else
  {
    drawClock(t.timeStr, style->bodyColour);
  }
}

// Two lines of default-font text: line1 on top, task name below
static void drawGroupTaskLines(const char *line1, const char *task)
{
  canvas_group_task.fillScreen(0x0000);
  canvas_group_task.setFont();
  canvas_group_task.setTextSize(1);
  canvas_group_task.setCursor(0, 1);
  canvas_group_task.setTextColor(colour(WHITE));
  canvas_group_task.print(line1);
  canvas_group_task.setCursor(0, 9);
  canvas_group_task.print(task);
  blit(canvas_group_task, 56, 0);
}

// Round/group/flight and task name at (56,0)
static void drawGroupTask(const TimeInfo &t)
{
  char line1[40];

  // Task "Superfly" (idle): blank
  if (strcmp(t.task, "Superfly") == 0)
  {
    canvas_group_task.fillScreen(0x0000);
    blit(canvas_group_task, 56, 0);
  }
  // Flight 1: always show "Round-n Group-x" and the task name
  else if (strcmp(t.flight, "1") == 0)
  {
    snprintf(line1, sizeof(line1), "Round-%s Group-%s", t.round, t.group);
    drawGroupTaskLines(line1, t.task);
  }
  // Later flights: alternate by the last seconds digit:
  // 4 = "RO-n GR-x FL-n" + task name, 9 = "Flight n", otherwise blank
  else if (t.timeStr[3] == '4')
  {
    snprintf(line1, sizeof(line1), "RO-%s GR-%s FL-%s", t.round, t.group, t.flight);
    drawGroupTaskLines(line1, t.task);
  }
  else if (t.timeStr[3] == '9')
  {
    canvas_group_task.fillScreen(0x0000);
    canvas_group_task.setFont(&FreeSansBold9pt7b);
    canvas_group_task.setTextSize(1);
    canvas_group_task.setCursor(10, 13);
    canvas_group_task.setTextColor(colour(WHITE));
    canvas_group_task.print("Flight ");
    canvas_group_task.print(t.flight);
    blit(canvas_group_task, 56, 0);
  }
  else
  {
    canvas_group_task.fillScreen(0x0000);
    blit(canvas_group_task, 56, 0);
  }
}

void displayBegin()
{
  // Module configuration
  HUB75_I2S_CFG mxconfig(
      PANEL_RES_X, // module width
      PANEL_RES_Y, // module height
      PANEL_CHAIN, // Chain length
      _pins        // Pin mapping
  );
  mxconfig.clkphase = false;
  mxconfig.driver = HUB75_I2S_CFG::FM6126A;
  mxconfig.i2sspeed = HUB75_I2S_CFG::HZ_20M;

  matrix = new MatrixPanel_I2S_DMA(mxconfig);

  matrix->begin();
  matrix->setBrightness8(255); // 0-255
  matrix->clearScreen();

  // Wrap the physical panel chain in a virtual 160x64 display
  dma_display = new VirtualMatrixPanel((*matrix), NUM_ROWS, NUM_COLS, PANEL_RES_X, PANEL_RES_Y, VIRTUAL_MATRIX_CHAIN_TYPE);

  drawSplash("Superfly", WHITE);
}

void drawTime(const TimeInfo &t)
{
  drawGroupTask(t);
  drawSection(t);
}

void drawRoster(const char *const names[], int count)
{
  int y = 0;
  canvas_time.fillScreen(0x0000);
  canvas_time.setFont();
  canvas_time.setTextSize(1);
  canvas_time.setTextColor(colour(WHITE));
  for (int i = 0; i < count; i++)
  {
    canvas_time.setCursor(2, y); // Default font: cursor is top-left of the text
    canvas_time.print(names[i]);
    y += 8;
  }
  drawLabel("Pilots", {0, 15, 15});
  blit(canvas_time, 0, 18);
}
