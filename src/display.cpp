#include "config.h"
#include <Arduino.h>
#include <ESP32-VirtualMatrixPanel-I2S-DMA.h>
#include <Adafruit_GFX.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include "../fonts/consolab32pt7b.h"
#include "../fonts/consola8pt7b.h"
#include "../fonts/consolab9pt7b.h"
#include "display.h"

static HUB75_I2S_CFG::i2s_pins _pins = {R1_PIN, G1_PIN, B1_PIN, R2_PIN, G2_PIN, B2_PIN, A_PIN, B_PIN, C_PIN, D_PIN, E_PIN, LAT_PIN, OE_PIN, CLK_PIN};

static MatrixPanel_I2S_DMA *matrix = nullptr;

// Virtual 160x64 display built on top of the physical panel chain
static VirtualMatrixPanel *dma_display = nullptr;

// An off-screen canvas together with where it is blitted on the display
struct Region
{
  GFXcanvas16 canvas;
  int16_t x, y; // top-left on the display

  Region(int16_t w, int16_t h, int16_t x, int16_t y) : canvas(w, h), x(x), y(y) {}
};

static Region REGION_TIME(160, 46, 0, 18);  // Time / pilot roster block
static Region REGION_TYPE(56, 17, 0, 0);    // Section label (Work, Prep, ...)
static Region REGION_GROUP(104, 17, 56, 0); // Round/group/flight and task name
static Region REGION_TOP(160, 17, 0, 0);    // Whole top row (Announcement: scrolling task name)

// Copy of everything flushed to the display, so a section transition can scroll the new screen
// in while the old one (screenOld) scrolls out
static GFXcanvas16 screenShadow(160, 64);
static GFXcanvas16 screenOld(160, 64);

// Section transition: a vertical scroll. While it runs, flush() only updates screenShadow, and
// sectionScrollTick() draws the display: the old screen moves down and off while the new one
// moves in from the top.
static const uint32_t SECTION_SCROLL_MS = 400; // Duration of the scroll
static bool sectionScrolling = false;
static bool scrollDirty = false; // Something was flushed during the scroll
static int scrollOffset = -1;    // Rows the screens have moved so far (0 = old only, height = new only)
static uint32_t scrollStartMs = 0;
static char lastSection[3] = ""; // Section code last drawn; empty until the first draw

// Font, size and position of a piece of text within a Region.
// font == nullptr selects the built-in font, whose (x,y) is the text's top-left;
// for GFX fonts (x,y) is the BASE LINE.
struct TextStyle
{
  const GFXfont *font;
  uint8_t size;
  int16_t x, y;
};

static const TextStyle STYLE_SPLASH = {&FreeSansBold18pt7b, 1, 8, 30};
// Announcement: "R3 GA", centred horizontally. The R and G labels use the label-size font, the
// round and group values the Consolas countdown font; all share the baseline (bottom aligned).
static const TextStyle STYLE_ANNOUNCE_LABEL = {&FreeSansBold18pt7b, 1, 0, 43};
static const TextStyle STYLE_ANNOUNCE_VALUE = {&consolab32pt7b, 1, 0, 43};
static const int ANNOUNCE_PAIR_GAP = 8; // Blank pixels between the round and group pairs
// Countdown digits, each pair 2 x 35 px = 70 wide. MM and SS are positioned separately;
// the colon (CLOCK_LAYOUT.colonX) should sit midway between the end of MM and the start of SS.
static const TextStyle STYLE_CLOCK_MM = {&consolab32pt7b, 1, 5, 43};  // Spans x=5..75
static const TextStyle STYLE_CLOCK_SS = {&consolab32pt7b, 1, 85, 43}; // Spans x=85..155
// Top row text (section label, Prep small countdown, round/group and task name): FreeSansBold 9pt.
// Proportional, so how many characters fit depends on the text. Consolas alternatives:
// consolab9pt7b {0, 12} at 10 px per character, consola8pt7b {0, 13} at 9 px per character.
static const TextStyle STYLE_LABEL = {&FreeSansBold9pt7b, 1, 1, 12};
// For labels longer than 5 characters ("Pilots")
static const TextStyle STYLE_LABEL_SMALL = STYLE_LABEL;
static const TextStyle STYLE_ANNOUNCE_TASK = STYLE_LABEL;
static const TextStyle STYLE_GROUP_TEXT = STYLE_LABEL;
static const TextStyle STYLE_FLIGHT = {&FreeSansBold9pt7b, 1, 10, 13};

// Pilot roster: names in columns of ROSTER_ROWS, grouped into pages that fit the region width.
// A page is held for ROSTER_PAGE_HOLD_MS, then the next one scrolls in quickly from the right.
// STYLE_ROSTER.x is 0; each column's x is added when drawing. Baselines are 13, 28, 43.
static const TextStyle STYLE_ROSTER = {&FreeSansBold9pt7b, 1, 0, 13};
static const int ROSTER_ROWS = 3;
static const int ROSTER_ROW_PITCH = 15;               // Baseline spacing, spreads 3 rows evenly over 46 px
static const int ROSTER_MAX = 50;                     // Matches the pilot store
static const int ROSTER_NAME_LEN = 40;                // Matches the pilot store
static const int ROSTER_MARGIN_X = 2;                 // Left and right margin of a page
static const int ROSTER_COL_GAP = 12;                 // Blank pixels between columns
static const int ROSTER_PASSES = 2;                   // Trips through all pages before a temporary roster ends
static const uint32_t ROSTER_PAGE_HOLD_MS = 5000;     // How long each page is shown
static const uint32_t ROSTER_PAGE_SCROLL_MS = 300;    // Duration of the scroll to the next page
static const int ROSTER_DASH_LEN = 2;                 // Page indicator: a dash per page on the last row
static const int ROSTER_DASH_PITCH = 4;               // Distance between dash starts

// Countdown colon: two dots centred between digit pairs (the 4-digit timeStr has no colon)
struct ClockLayout
{
  int16_t colonX;
  int16_t dotTopY, dotBottomY;
  int16_t dotRadius;
};

static const ClockLayout CLOCK_LAYOUT = {80, 14, 31, 2};

struct Rgb
{
  uint8_t r, g, b; // 0-15 per channel, as used by color444()
};

static const Rgb WHITE = {15, 15, 15};
static const Rgb ANNOUNCE_LABEL_COLOUR = {0, 15, 0}; // Announcement R and G letters; the values use the section colour
static const Rgb ROSTER_DOT_COLOUR = {15, 15, 15};   // Roster page dashes for the other pages
static const Rgb ROSTER_DOT_ACTIVE = {0, 15, 0};     // Roster page dash for the current page

enum class LabelKind : uint8_t
{
  Text,      // fixed text from SectionStyle::label
  TimeOfDay, // the "HH:MM" string as sent
  None       // blank
};

// How one section type (the "sc" code) is drawn
struct SectionStyle
{
  const char *sc;
  LabelKind labelKind;
  const char *label; // used when labelKind == Text
  Rgb labelColour;
  const char *splash; // nullptr: draw the countdown; otherwise draw this text instead
  Rgb bodyColour;
  bool prepLayout;     // Pilot roster in the main block; label alternates with a small timer
  bool flightNumber;   // Flights after the first: show "Flight n" continuously at top right
  bool announceLayout; // Round and group in large letters in the main block
};

static const char *SC_WAITING = "WA";
static const char *SC_TIME_OF_DAY = "TD";
static const char *TASK_ALL_UP = "All Up"; // Task names ("tn") of the All Up task start with this

static const SectionStyle SECTIONS[] = {
    {"LT", LabelKind::Text, "Land", {15, 15, 0}, nullptr, {15, 15, 0}, false, true},
    {"WT", LabelKind::Text, "Work ", {0, 15, 0}, nullptr, {0, 15, 0}, false, true},
    {"NF", LabelKind::Text, "NoFly", {15, 0, 0}, nullptr, {15, 0, 0}, false, true},
    {"PT", LabelKind::Text, "Prep", {0, 15, 15}, nullptr, {0, 15, 15}, true},
    {"WA", LabelKind::Text, "Wait ", WHITE, nullptr, {15, 0, 15}},
    {"AN", LabelKind::Text, "Speak", WHITE, nullptr, WHITE, false, false, true},
    {"TT", LabelKind::Text, "Test", {15, 15, 7}, nullptr, {15, 15, 7}},
    {"TD", LabelKind::TimeOfDay, nullptr, WHITE, "Superfly", WHITE},
};

// "WA" (waiting for next group) at 0000: no label, red countdown
static const SectionStyle WAITING_ZERO = {"", LabelKind::None, nullptr, WHITE, nullptr, {15, 0, 0}};

// Unknown codes (including "ST"): no label, white countdown
static const SectionStyle UNKNOWN_SECTION = {"", LabelKind::None, nullptr, WHITE, nullptr, WHITE};

static const SectionStyle *findSectionStyle(const TimeInfo &t)
{
  if (strcmp(t.sc, SC_WAITING) == 0 && strcmp(t.timeStr, "0000") == 0)
  {
    return &WAITING_ZERO;
  }
  for (const SectionStyle &s : SECTIONS)
  {
    if (strcmp(t.sc, s.sc) == 0)
    {
      return &s;
    }
  }
  return &UNKNOWN_SECTION;
}

static uint16_t colour(const Rgb &c)
{
  return dma_display->color444(c.r, c.g, c.b);
}

static void clearRegion(Region &r)
{
  r.canvas.fillScreen(0x0000);
}

// Link-health pixel in the top right corner, drawn over whatever the regions blit there
static const int16_t STATUS_PIXEL_X = 159;
static const int16_t STATUS_PIXEL_Y = 0;
static uint16_t statusColour = 0x0000;

// Copy the region's canvas to the display (during a section scroll, only to the shadow copy)
static void flush(Region &r)
{
  const int w = r.canvas.width();
  const int sw = screenShadow.width();
  for (int y = 0; y < r.canvas.height(); y++)
  {
    memcpy(screenShadow.getBuffer() + (r.y + y) * sw + r.x, r.canvas.getBuffer() + y * w, (size_t)w * sizeof(uint16_t));
  }
  if (sectionScrolling)
  {
    scrollDirty = true;
    return;
  }
  dma_display->drawRGBBitmap(r.x, r.y, r.canvas.getBuffer(), w, r.canvas.height());
  dma_display->drawPixel(STATUS_PIXEL_X, STATUS_PIXEL_Y, statusColour);
}

// Draws the display with the screens moved down by offset rows: the new screen's bottom rows
// fill the top, the old screen's top rows the rest
static void drawScrollFrame(int offset)
{
  const int w = screenShadow.width();
  const int h = screenShadow.height();

  if (offset > 0)
  {
    dma_display->drawRGBBitmap(0, 0, screenShadow.getBuffer() + (h - offset) * w, w, offset);
  }
  if (offset < h)
  {
    dma_display->drawRGBBitmap(0, offset, screenOld.getBuffer(), w, h - offset);
  }
  dma_display->drawPixel(STATUS_PIXEL_X, STATUS_PIXEL_Y, statusColour);
}

// Starts scrolling from what is on the display now; the caller then draws the new screen
static void sectionScrollBegin()
{
  if (!sectionScrolling) // A scroll already running just carries on towards the newest screen
  {
    memcpy(screenOld.getBuffer(), screenShadow.getBuffer(), (size_t)screenShadow.width() * screenShadow.height() * sizeof(uint16_t));
    sectionScrolling = true;
    scrollDirty = false;
    scrollOffset = 0;
    scrollStartMs = millis();
  }
}

void sectionScrollTick()
{
  if (!sectionScrolling)
  {
    return;
  }

  const int h = screenShadow.height();
  uint32_t elapsed = millis() - scrollStartMs;
  int offset = elapsed >= SECTION_SCROLL_MS ? h : (int)(elapsed * h / SECTION_SCROLL_MS);

  if (offset >= h)
  {
    sectionScrolling = false;
  }
  // Redraw when the scroll has moved, or the new screen changed meanwhile (scrolling text, digit roll)
  if (offset != scrollOffset || scrollDirty)
  {
    drawScrollFrame(offset);
  }
  scrollDirty = false;
  scrollOffset = offset;
}

static void clearAndFlush(Region &r)
{
  clearRegion(r);
  flush(r);
}

// Print text into a region (does not clear or flush); dx/dy shift the style's x/y
static void drawText(Region &r, const TextStyle &s, const Rgb &c, const char *text, int16_t dx = 0, int16_t dy = 0)
{
  r.canvas.setFont(s.font);
  r.canvas.setTextSize(s.size);
  r.canvas.setTextColor(colour(c));
  r.canvas.setCursor(s.x + dx, s.y + dy);
  r.canvas.print(text);
}

// GFX fonts advance the cursor by a fixed amount per digit, but each glyph's ink has its own
// width and offset, so normal text looks like it shifts as the digits change. These draw each
// glyph with its ink centred in its advance cell instead (size 1 GFX fonts only).
static const GFXglyph *glyphFor(const GFXfont *f, char ch)
{
  uint8_t u = (uint8_t)ch;
  if (u < f->first || u > f->last)
  {
    return nullptr;
  }
  return &f->glyph[u - f->first];
}

// Total advance of text: constant for digits, whatever their value
static int16_t steadyWidth(const TextStyle &s, const char *text)
{
  int16_t w = 0;
  for (; *text; text++)
  {
    const GFXglyph *g = glyphFor(s.font, *text);
    if (g != nullptr)
    {
      w += g->xAdvance;
    }
  }
  return w;
}

// Like drawText; dx shifts the style's x, which is the left edge of the first cell; dy shifts y
static void drawSteadyText(Region &r, const TextStyle &s, const Rgb &c, const char *text, int16_t dx = 0, int16_t dy = 0)
{
  for (; *text; text++)
  {
    const GFXglyph *g = glyphFor(s.font, *text);
    if (g == nullptr)
    {
      continue;
    }
    char one[2] = {*text, '\0'};
    drawText(r, s, c, one, dx + (g->xAdvance - g->width) / 2 - g->xOffset, dy);
    dx += g->xAdvance;
  }
}

// Like drawSteadyText, but centred horizontally in the region (the style's x is ignored)
static void drawSteadyTextCentered(Region &r, const TextStyle &s, const Rgb &c, const char *text)
{
  drawSteadyText(r, s, c, text, (r.canvas.width() - steadyWidth(s, text)) / 2 - s.x);
}

// "Superfly" splash text in the time block
static void drawSplash(const char *text, const Rgb &c)
{
  clearRegion(REGION_TIME);
  drawText(REGION_TIME, STYLE_SPLASH, c, text);
  flush(REGION_TIME);
}

// Round and group centred in the time block: label letter, then its value, for each
static void drawRoundGroup(const TimeInfo &t, const Rgb &c)
{
  const char *parts[4] = {"R", t.round, "G", t.group};
  const TextStyle *styles[4] = {&STYLE_ANNOUNCE_LABEL, &STYLE_ANNOUNCE_VALUE, &STYLE_ANNOUNCE_LABEL, &STYLE_ANNOUNCE_VALUE};

  int16_t total = ANNOUNCE_PAIR_GAP;
  for (int i = 0; i < 4; i++)
  {
    total += steadyWidth(*styles[i], parts[i]);
  }

  int16_t x = (REGION_TIME.canvas.width() - total) / 2;
  clearRegion(REGION_TIME);
  REGION_TIME.canvas.setTextWrap(false);
  for (int i = 0; i < 4; i++)
  {
    drawText(REGION_TIME, *styles[i], i % 2 == 0 ? ANNOUNCE_LABEL_COLOUR : c, parts[i], x);
    x += steadyWidth(*styles[i], parts[i]);
    if (i == 1)
    {
      x += ANNOUNCE_PAIR_GAP;
    }
  }
  REGION_TIME.canvas.setTextWrap(true);
  flush(REGION_TIME);
}

// Distance between a rolling digit and the next one above it: the 42 px digit plus a gap. More
// than the 46 px region height minus the digit top, so the new digit starts fully out of view.
static const int CLOCK_ROLL_PITCH = 50;

// How far (in pixels, eased) the digits have rolled at this step of the transition
static int clockRollOffset(int step)
{
  int32_t den = CLOCK_ROLL_STEPS + 1;
  int32_t num = step;
  // smoothstep: p * p * (3 - 2p) with p = num / den
  return (int)(num * num * (3 * den - 2 * num) * CLOCK_ROLL_PITCH / (den * den * den));
}

// Countdown digits with the colon drawn as two dots. A digit that is about to change (nextTimeStr)
// is drawn part-way through its roll while t.rollStep > 0.
static void drawClock(const TimeInfo &t, const Rgb &c)
{
  clearRegion(REGION_TIME);
  REGION_TIME.canvas.fillCircle(CLOCK_LAYOUT.colonX, CLOCK_LAYOUT.dotBottomY, CLOCK_LAYOUT.dotRadius, colour(c));
  REGION_TIME.canvas.fillCircle(CLOCK_LAYOUT.colonX, CLOCK_LAYOUT.dotTopY, CLOCK_LAYOUT.dotRadius, colour(c));

  const int cellWidth = glyphFor(STYLE_CLOCK_MM.font, '0')->xAdvance;
  const int rolled = t.rollStep > 0 ? clockRollOffset(t.rollStep) : 0;
  for (int i = 0; i < 4; i++)
  {
    const TextStyle &s = i < 2 ? STYLE_CLOCK_MM : STYLE_CLOCK_SS;
    int16_t cell = (i % 2) * cellWidth;
    char now[2] = {t.timeStr[i], '\0'};
    if (rolled > 0 && t.nextTimeStr[i] != t.timeStr[i])
    {
      char next[2] = {t.nextTimeStr[i], '\0'};
      drawSteadyText(REGION_TIME, s, c, now, cell, rolled);
      drawSteadyText(REGION_TIME, s, c, next, cell, rolled - CLOCK_ROLL_PITCH);
    }
    else
    {
      drawSteadyText(REGION_TIME, s, c, now, cell);
    }
  }
  flush(REGION_TIME);
}

static void drawLabel(const char *text, const Rgb &c, const TextStyle &style = STYLE_LABEL)
{
  clearRegion(REGION_TYPE);
  drawText(REGION_TYPE, style, c, text);
  flush(REGION_TYPE);
}

static void clearLabel()
{
  clearAndFlush(REGION_TYPE);
}

// Announcement: the task name scrolls right to left across the whole top row, in the label font.
// Two copies are drawn so the text wraps around seamlessly.
static const int ANNOUNCE_GAP = 40;                  // Blank pixels before the text repeats
static const uint32_t ANNOUNCE_SCROLL_PX_PER_S = 40; // Scroll speed
static bool announceActive = false;
static char announceText[50];
static int announcePeriod = 1; // Text width plus gap; one full scroll
static uint32_t announceStartMs = 0;
static int announceLastShift = -1;

static int announceShift()
{
  return (int)(((uint64_t)(millis() - announceStartMs) * ANNOUNCE_SCROLL_PX_PER_S / 1000) % (uint64_t)announcePeriod);
}

static void drawAnnounceFrame(int shift)
{
  GFXcanvas16 &cv = REGION_TOP.canvas;

  clearRegion(REGION_TOP);
  cv.setTextWrap(false); // Otherwise text past the right edge wraps to the next line
  for (int copy = 0; copy < 2; copy++)
  {
    drawText(REGION_TOP, STYLE_ANNOUNCE_TASK, WHITE, announceText, copy * announcePeriod - shift);
  }
  cv.setTextWrap(true);
  flush(REGION_TOP);
}

// Starts (or, if the task text is unchanged, keeps) the scroll and draws the current frame
static void drawAnnounceTop(const char *task)
{
  GFXcanvas16 &cv = REGION_TOP.canvas;

  if (!announceActive || strcmp(task, announceText) != 0)
  {
    strlcpy(announceText, task, sizeof(announceText));
    int16_t x1, y1;
    uint16_t w, h;
    cv.setTextWrap(false); // getTextBounds also wraps at the canvas width
    cv.setFont(STYLE_ANNOUNCE_TASK.font);
    cv.setTextSize(STYLE_ANNOUNCE_TASK.size);
    cv.getTextBounds(announceText, 0, 0, &x1, &y1, &w, &h);
    cv.setTextWrap(true);
    announcePeriod = STYLE_ANNOUNCE_TASK.x + x1 + (int)w + ANNOUNCE_GAP;
    announceStartMs = millis();
    announceActive = true;
  }
  announceLastShift = announceShift();
  drawAnnounceFrame(announceLastShift);
}

void announceTick()
{
  if (!announceActive)
  {
    return;
  }
  int shift = announceShift();
  if (shift != announceLastShift)
  {
    announceLastShift = shift;
    drawAnnounceFrame(shift);
  }
}

static void redrawRoster(); // Defined with the roster code below

// Prep: the label and the small countdown swap with a vertical scroll (the old content moves up
// and out while the new content rises in from below). The two images are kept in off-screen
// canvases and composed row by row into REGION_TYPE while the transition runs.
// The alternation follows the round/group and task-name cycle of REGION_GROUP: the countdown
// is shown while round/group is (the longer period), the label while the task name is.
static const uint32_t PREP_SCROLL_MS = 300; // Duration of one transition (= GROUP_SCROLL_MS)
static GFXcanvas16 prepFrom(56, 17);        // Same size as REGION_TYPE
static GFXcanvas16 prepTo(56, 17);
static int8_t prepPhase = -1;               // -1 unknown, 0 countdown showing, 1 label showing
static bool prepAnimating = false;
static uint32_t prepStartMs = 0;
static int prepLastOffset = -1;
static char prepTimeStr[5];                 // Countdown digits last drawn
static const SectionStyle *prepStyle = nullptr;

static bool groupShowsTask(); // Defined with the round/group alternation below
static void renderPrep();

static void copyCanvas(GFXcanvas16 &dst, GFXcanvas16 &src)
{
  memcpy(dst.getBuffer(), src.getBuffer(), (size_t)src.width() * src.height() * sizeof(uint16_t));
}

// Shows the transition with the old image moved up by offset rows (0 = old only, height = new only)
static void drawPrepTransitionFrame(int offset)
{
  const int w = REGION_TYPE.canvas.width();
  const int h = REGION_TYPE.canvas.height();
  uint16_t *dst = REGION_TYPE.canvas.getBuffer();
  const uint16_t *from = prepFrom.getBuffer();
  const uint16_t *to = prepTo.getBuffer();

  for (int y = 0; y < h; y++)
  {
    int sy = y + offset;
    const uint16_t *src = sy < h ? from + sy * w : to + (sy - h) * w;
    memcpy(dst + y * w, src, (size_t)w * sizeof(uint16_t));
  }
  flush(REGION_TYPE);
}

void prepLabelTick()
{
  // Switch between countdown and label when the round/group line switches to/from the task name
  if (!prepAnimating && prepPhase != -1 && prepStyle != nullptr && (groupShowsTask() ? 1 : 0) != prepPhase)
  {
    renderPrep();
  }

  if (!prepAnimating)
  {
    return;
  }

  uint32_t elapsed = millis() - prepStartMs;
  if (elapsed >= PREP_SCROLL_MS)
  {
    prepAnimating = false;
    copyCanvas(REGION_TYPE.canvas, prepTo);
    flush(REGION_TYPE);
    return;
  }
  int offset = (int)(elapsed * REGION_TYPE.canvas.height() / PREP_SCROLL_MS);
  if (offset != prepLastOffset)
  {
    prepLastOffset = offset;
    drawPrepTransitionFrame(offset);
  }
}

// Prep: draws the countdown or the label, whichever the round/group cycle calls for now
static void renderPrep()
{
  char text[8];
  const SectionStyle &style = *prepStyle;
  int8_t phase = groupShowsTask() ? 1 : 0;
  bool transition = prepPhase != -1 && prepPhase != phase;

  // What is on screen now becomes the outgoing image (the finished image if one is mid-scroll)
  if (transition)
  {
    copyCanvas(prepFrom, prepAnimating ? prepTo : REGION_TYPE.canvas);
  }

  clearRegion(REGION_TYPE);
  if (phase == 1)
  {
    drawText(REGION_TYPE, STYLE_LABEL, style.labelColour, style.label);
  }
  else
  {
    snprintf(text, sizeof(text), "%.2s:%.2s", prepTimeStr, prepTimeStr + 2);
    drawSteadyTextCentered(REGION_TYPE, STYLE_LABEL, style.bodyColour, text);
  }
  prepPhase = phase;

  if (transition)
  {
    copyCanvas(prepTo, REGION_TYPE.canvas);
    prepAnimating = true;
    prepStartMs = millis();
    prepLastOffset = 0;
    drawPrepTransitionFrame(0);
  }
  else if (prepAnimating)
  {
    // The seconds changed mid-transition: update the incoming image, the tick redraws the frame
    copyCanvas(prepTo, REGION_TYPE.canvas);
    prepLastOffset = -1;
  }
  else
  {
    flush(REGION_TYPE);
  }
}

static void drawPrepLabel(const TimeInfo &t, const SectionStyle &style)
{
  strlcpy(prepTimeStr, t.timeStr, sizeof(prepTimeStr));
  prepStyle = &style;
  renderPrep();
}

// Section label at (0,0) and time block at (0,18)
static void drawSection(const TimeInfo &t)
{
  const SectionStyle *style = findSectionStyle(t);

  if (style->announceLayout)
  {
    // The top row is the scrolling task name, drawn by drawAnnounceTop()
  }
  else if (style->prepLayout)
  {
    drawPrepLabel(t, *style);
  }
  else
  {
    prepPhase = -1; // Leaving prep: the next prep starts without a transition
    prepAnimating = false;
    switch (style->labelKind)
    {
    case LabelKind::Text:
      drawLabel(style->label, style->labelColour);
      break;
    case LabelKind::TimeOfDay:
      drawLabel(t.timeOfDay, style->labelColour);
      break;
    case LabelKind::None:
      clearLabel();
      break;
    }
  }

  if (style->prepLayout)
  {
    redrawRoster();
  }
  else if (style->announceLayout)
  {
    drawRoundGroup(t, style->bodyColour);
  }
  else if (style->splash != nullptr)
  {
    drawSplash(style->splash, style->bodyColour);
  }
  else if (t.hideClock)
  {
    clearAndFlush(REGION_TIME);
  }
  else
  {
    drawClock(t, style->bodyColour);
  }
}

// Round/group and task name alternate in REGION_GROUP, one line at a time. Each cycle:
//   1. round/group, held for GROUP_ROUNDGROUP_MS
//   2. vertical scroll (the old line moves up and out while the new one rises in from below,
//      like the Prep label) to the task name
//   3. the task name: if wider than the region it pauses at its start, scrolls left to its end
//      and pauses there (GROUP_TASK_PAUSE_MS each); if it fits it is held for GROUP_TASK_FIT_MS
//   4. vertical scroll back to round/group
// The lines are rendered into two off-screen images (the task image is redrawn as it scrolls
// horizontally) and composed row by row into REGION_GROUP.
static const uint32_t GROUP_ROUNDGROUP_MS = 5000;  // Round/group is shown this long
static const uint32_t GROUP_SCROLL_MS = 300;       // Duration of each vertical scroll
static const uint32_t GROUP_TASK_PAUSE_MS = 300;   // Pause before and after the task name scrolls
static const uint32_t GROUP_TASK_FIT_MS = 3000;    // How long a task name that fits is shown
static const uint32_t GROUP_TASK_PX_PER_S = 40;    // Horizontal scroll speed
static Region GROUP_IMAGE_A(104, 17, 0, 0);        // Round/group; same size as REGION_GROUP
static Region GROUP_IMAGE_B(104, 17, 0, 0);        // Task name
static bool groupActive = false;                   // REGION_GROUP is showing the alternating lines
static char groupText[2][50];                      // [0] round/group, [1] task name
static int groupOverflow = 0;                      // Pixels the task name is wider than the region
static uint32_t groupTaskMs = 0;                   // How long the task name phase lasts
static int groupTaskShift = -1;                    // Shift the task image is drawn at; -1 = not drawn
static uint32_t groupStartMs = 0;
static int groupLastKey = -1;

// Shows the 'to' image scrolled in from the 'from' image by offset rows (offset = height: 'to' only)
static void drawGroupFrame(Region &fromImage, Region &toImage, int offset)
{
  const int w = REGION_GROUP.canvas.width();
  const int h = REGION_GROUP.canvas.height();
  uint16_t *dst = REGION_GROUP.canvas.getBuffer();
  const uint16_t *from = fromImage.canvas.getBuffer();
  const uint16_t *to = toImage.canvas.getBuffer();

  for (int y = 0; y < h; y++)
  {
    int sy = y + offset;
    const uint16_t *src = sy < h ? from + sy * w : to + (sy - h) * w;
    memcpy(dst + y * w, src, (size_t)w * sizeof(uint16_t));
  }
  flush(REGION_GROUP);
}

// Draws the task name into its image, shifted left by shift pixels
static void renderGroupTask(int shift)
{
  if (shift == groupTaskShift)
  {
    return;
  }
  groupTaskShift = shift;
  clearRegion(GROUP_IMAGE_B);
  GROUP_IMAGE_B.canvas.setTextWrap(false); // Long text is cut off at the edge instead of wrapping
  drawText(GROUP_IMAGE_B, STYLE_GROUP_TEXT, WHITE, groupText[1], -shift);
  GROUP_IMAGE_B.canvas.setTextWrap(true);
}

void groupTaskTick()
{
  // Without a task name there is nothing to alternate with
  if (!groupActive || groupText[1][0] == '\0')
  {
    return;
  }

  const int h = REGION_GROUP.canvas.height();
  const uint32_t period = GROUP_ROUNDGROUP_MS + 2 * GROUP_SCROLL_MS + groupTaskMs;
  const uint32_t e = (millis() - groupStartMs) % period;

  Region *from = &GROUP_IMAGE_A;
  Region *to = &GROUP_IMAGE_A;
  int offset = h;    // Rows scrolled; h shows 'to' only
  int shift = 0;     // Horizontal shift of the task image
  int phase;
  int value;         // What changes within the phase, to tell when to redraw

  if (e < GROUP_ROUNDGROUP_MS)
  {
    phase = 0;
    value = 0;
  }
  else if (e < GROUP_ROUNDGROUP_MS + GROUP_SCROLL_MS)
  {
    phase = 1; // Round/group scrolls out, task name (at its start) scrolls in
    offset = (int)((e - GROUP_ROUNDGROUP_MS) * h / GROUP_SCROLL_MS);
    value = offset;
    to = &GROUP_IMAGE_B;
  }
  else if (e < GROUP_ROUNDGROUP_MS + GROUP_SCROLL_MS + groupTaskMs)
  {
    phase = 2; // Task name: pause, scroll horizontally, pause
    uint32_t t = e - GROUP_ROUNDGROUP_MS - GROUP_SCROLL_MS;
    if (groupOverflow > 0 && t > GROUP_TASK_PAUSE_MS)
    {
      shift = (int)((t - GROUP_TASK_PAUSE_MS) * GROUP_TASK_PX_PER_S / 1000);
      if (shift > groupOverflow)
      {
        shift = groupOverflow;
      }
    }
    value = shift;
    from = &GROUP_IMAGE_B;
    to = &GROUP_IMAGE_B;
  }
  else
  {
    phase = 3; // Task name (at its end) scrolls out, round/group scrolls in
    offset = (int)((e - GROUP_ROUNDGROUP_MS - GROUP_SCROLL_MS - groupTaskMs) * h / GROUP_SCROLL_MS);
    value = offset;
    shift = groupOverflow;
    from = &GROUP_IMAGE_B;
  }

  int key = phase * 1000 + value;
  if (key != groupLastKey)
  {
    groupLastKey = key;
    if (phase != 0)
    {
      renderGroupTask(shift);
    }
    drawGroupFrame(*from, *to, offset);
  }
}

// True while the round/group cycle is on the task name, including the scrolls that start and
// end it (the Prep label follows this)
static bool groupShowsTask()
{
  if (!groupActive)
  {
    return false;
  }
  const uint32_t period = GROUP_ROUNDGROUP_MS + 2 * GROUP_SCROLL_MS + groupTaskMs;
  const uint32_t e = (millis() - groupStartMs) % period;
  return e >= GROUP_ROUNDGROUP_MS && e < GROUP_ROUNDGROUP_MS + GROUP_SCROLL_MS + groupTaskMs;
}

// Starts alternating between line1 and task, or keeps going if they are unchanged
static void drawGroupTaskLines(const char *line1, const char *task)
{
  if (groupActive && strcmp(line1, groupText[0]) == 0 && strcmp(task, groupText[1]) == 0)
  {
    return;
  }

  strlcpy(groupText[0], line1, sizeof(groupText[0]));
  strlcpy(groupText[1], task, sizeof(groupText[1]));

  clearRegion(GROUP_IMAGE_A);
  GROUP_IMAGE_A.canvas.setTextWrap(false);
  drawText(GROUP_IMAGE_A, STYLE_GROUP_TEXT, WHITE, groupText[0]);
  GROUP_IMAGE_A.canvas.setTextWrap(true);

  groupOverflow = steadyWidth(STYLE_GROUP_TEXT, groupText[1]) - REGION_GROUP.canvas.width();
  if (groupOverflow > 0)
  {
    groupTaskMs = GROUP_TASK_PAUSE_MS + (uint32_t)groupOverflow * 1000 / GROUP_TASK_PX_PER_S + GROUP_TASK_PAUSE_MS;
  }
  else
  {
    groupOverflow = 0;
    groupTaskMs = GROUP_TASK_FIT_MS;
  }
  groupTaskShift = -1;

  groupActive = true;
  groupStartMs = millis();
  groupLastKey = 0;
  drawGroupFrame(GROUP_IMAGE_A, GROUP_IMAGE_A, REGION_GROUP.canvas.height());
}

// "Flight n" at (56,0)
static void drawFlightNumber(const TimeInfo &t)
{
  char line1[20];

  groupActive = false;
  snprintf(line1, sizeof(line1), "Flight %s", t.flight);
  clearRegion(REGION_GROUP);
  drawText(REGION_GROUP, STYLE_FLIGHT, WHITE, line1);
  flush(REGION_GROUP);
}

// "R: n Gr: x"; a multi-digit round drops the space after "R:" so the line still fits the region
static void formatRoundGroup(char *dst, size_t size, const TimeInfo &t)
{
  snprintf(dst, size, strlen(t.round) > 1 ? "R:%s Gr: %s" : "R: %s Gr: %s", t.round, t.group);
}

// Round/group/flight and task name at (56,0)
static void drawGroupTask(const TimeInfo &t)
{
  char line1[40];
  const SectionStyle *style = findSectionStyle(t);

  // Time of day (idle): blank
  if (strcmp(t.sc, SC_TIME_OF_DAY) == 0)
  {
    groupActive = false;
    clearAndFlush(REGION_GROUP);
  }
  // No-fly, working and landing: "Flight n" throughout, for every flight of the All Up
  // task (Task C) and for later flights of other tasks
  else if (style->flightNumber && strcmp(t.flight, "-") != 0 &&
           (strcmp(t.flight, "1") != 0 || strncmp(t.task, TASK_ALL_UP, strlen(TASK_ALL_UP)) == 0))
  {
    drawFlightNumber(t);
  }
  // Prep, and flight 1: always alternate "R: n Gr: x" and the task name
  else if (style->prepLayout || strcmp(t.flight, "1") == 0)
  {
    formatRoundGroup(line1, sizeof(line1), t);
    drawGroupTaskLines(line1, t.task);
  }
  // Later flights: alternate by the last seconds digit:
  // 4 = "R: n Gr: x" and the task name, 9 = "Flight n", otherwise blank
  else if (t.timeStr[3] == '4')
  {
    formatRoundGroup(line1, sizeof(line1), t);
    drawGroupTaskLines(line1, t.task);
  }
  else if (t.timeStr[3] == '9')
  {
    drawFlightNumber(t);
  }
  else
  {
    groupActive = false;
    clearAndFlush(REGION_GROUP);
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

void drawStatusPixel(int percent)
{
  if (percent < 0)
  {
    percent = 0;
  }
  if (percent > 100)
  {
    percent = 100;
  }
  // Red at 0, yellow at 50, green at 100 (each channel is full from its half-way point up)
  int r = (100 - percent) * 30 / 100;
  int g = percent * 30 / 100;
  statusColour = dma_display->color444(r > 15 ? 15 : r, g > 15 ? 15 : g, 0);
  dma_display->drawPixel(STATUS_PIXEL_X, STATUS_PIXEL_Y, statusColour);
}

void drawTime(const TimeInfo &t)
{
  // Roll frames only change the big digits; the rest was drawn at the start of the second
  if (t.rollStep > 0)
  {
    drawClock(t, findSectionStyle(t)->bodyColour);
    return;
  }

  // A different section type than the one on screen: scroll to it (not from the splash at start-up)
  if (lastSection[0] != '\0' && strcmp(t.sc, lastSection) != 0)
  {
    sectionScrollBegin();
  }
  strlcpy(lastSection, t.sc, sizeof(lastSection));

  if (findSectionStyle(t)->announceLayout)
  {
    groupActive = false;
    drawAnnounceTop(t.task);
  }
  else
  {
    announceActive = false;
    drawGroupTask(t);
  }
  drawSection(t);
}

// Roster state. Names are copied because the pilot store can change while scrolling.
static char rosterNames[ROSTER_MAX][ROSTER_NAME_LEN];
static int rosterCount = 0;
static const int ROSTER_MAX_COLS = (ROSTER_MAX + ROSTER_ROWS - 1) / ROSTER_ROWS;
static int16_t rosterColX[ROSTER_MAX_COLS];   // Column left edge within its page
static int16_t rosterColEnd[ROSTER_MAX_COLS]; // Column right edge within its page
static int rosterPageFirst[ROSTER_MAX_COLS + 1]; // First column of each page; the last entry is the column count
static int rosterPages = 1;
static bool rosterLoaded = false; // A roster has been received
static uint32_t rosterStartMs = 0;
static int rosterLastKey = -1; // Page and shift of the frame last drawn

// Draws one page with its left edge at baseX
static void drawRosterPage(int page, int baseX)
{
  const int width = REGION_TIME.canvas.width();

  for (int col = rosterPageFirst[page]; col < rosterPageFirst[page + 1]; col++)
  {
    int x = baseX + rosterColX[col];
    if (x >= width || baseX + rosterColEnd[col] <= 0)
    {
      continue;
    }
    for (int row = 0; row < ROSTER_ROWS; row++)
    {
      int i = col * ROSTER_ROWS + row;
      if (i >= rosterCount)
      {
        break;
      }
      drawText(REGION_TIME, STYLE_ROSTER, WHITE, rosterNames[i], x, row * ROSTER_ROW_PITCH);
    }
  }
}

// One 2 px dash per page along the last row, the current page in green; nothing for a single page
static void drawRosterDots(int active)
{
  if (rosterPages < 2)
  {
    return;
  }
  GFXcanvas16 &cv = REGION_TIME.canvas;
  int total = rosterPages * ROSTER_DASH_PITCH - (ROSTER_DASH_PITCH - ROSTER_DASH_LEN);
  int x0 = (cv.width() - total) / 2;
  for (int p = 0; p < rosterPages; p++)
  {
    cv.drawFastHLine(x0 + p * ROSTER_DASH_PITCH, cv.height() - 1, ROSTER_DASH_LEN, colour(p == active ? ROSTER_DOT_ACTIVE : ROSTER_DOT_COLOUR));
  }
}

// Draws page, or page and the next one scrolling in from the right (shift pixels moved left)
static void drawRosterFrame(int page, int shift)
{
  GFXcanvas16 &cv = REGION_TIME.canvas;
  const int width = cv.width();
  const int next = (page + 1) % rosterPages;

  clearRegion(REGION_TIME);
  cv.setTextWrap(false); // Otherwise text past the right edge wraps to the next line
  drawRosterPage(page, -shift);
  if (shift > 0)
  {
    drawRosterPage(next, width - shift);
  }
  cv.setTextWrap(true);
  drawRosterDots(shift * 2 < width ? page : next);
  flush(REGION_TIME);
}

// Shows the frame for elapsed ms since the roster started: each page is held, then scrolls to
// the next (a single page just stays). Redraws only if the frame differs from the last one.
static void rosterFrameAt(uint32_t elapsed, bool force)
{
  const int width = REGION_TIME.canvas.width();
  const uint32_t cycle = ROSTER_PAGE_HOLD_MS + (rosterPages > 1 ? ROSTER_PAGE_SCROLL_MS : 0);
  const uint32_t within = elapsed % cycle;
  const int page = (int)((elapsed / cycle) % (uint32_t)rosterPages);
  int shift = 0;

  if (within >= ROSTER_PAGE_HOLD_MS)
  {
    shift = (int)((within - ROSTER_PAGE_HOLD_MS) * width / ROSTER_PAGE_SCROLL_MS);
  }

  int key = page * 256 + shift;
  if (force || key != rosterLastKey)
  {
    rosterLastKey = key;
    drawRosterFrame(page, shift);
  }
}

bool rosterTick(bool endless)
{
  if (!rosterLoaded)
  {
    return false;
  }

  uint32_t elapsed = millis() - rosterStartMs;
  if (!endless)
  {
    // The trips end on the last page's hold, without scrolling on to the next
    const uint32_t cycle = ROSTER_PAGE_HOLD_MS + (rosterPages > 1 ? ROSTER_PAGE_SCROLL_MS : 0);
    uint32_t total = cycle * rosterPages * ROSTER_PASSES - (rosterPages > 1 ? ROSTER_PAGE_SCROLL_MS : 0);
    if (elapsed >= total)
    {
      return false;
    }
  }

  rosterFrameAt(elapsed, false);
  return true;
}

// Draws the current roster frame, or a blank main block if no roster has been received
static void redrawRoster()
{
  if (!rosterLoaded)
  {
    clearAndFlush(REGION_TIME);
    return;
  }
  rosterFrameAt(millis() - rosterStartMs, true);
}

void rosterBegin(const char *const names[], int count, const char *label)
{
  if (count > ROSTER_MAX)
  {
    count = ROSTER_MAX;
  }
  if (count < 0)
  {
    count = 0;
  }

  // The host repeats the prep roster during prep. If the list is unchanged, let the scroll carry
  // on instead of restarting it from the start (which shows as a jump).
  if (label == nullptr && rosterLoaded && count == rosterCount)
  {
    bool same = true;
    for (int i = 0; i < count && same; i++)
    {
      char name[ROSTER_NAME_LEN];
      strlcpy(name, names[i], sizeof(name));
      same = strcmp(name, rosterNames[i]) == 0;
    }
    if (same)
    {
      return;
    }
  }

  rosterCount = count;
  for (int i = 0; i < count; i++)
  {
    strlcpy(rosterNames[i], names[i], ROSTER_NAME_LEN);
  }

  // Lay the names out in columns; each column is as wide as its widest name. A column that
  // would run past the right margin starts a new page.
  GFXcanvas16 &cv = REGION_TIME.canvas;
  cv.setTextWrap(false); // getTextBounds also wraps at the canvas width
  cv.setFont(STYLE_ROSTER.font);
  cv.setTextSize(STYLE_ROSTER.size);
  int x = ROSTER_MARGIN_X;
  int columns = 0;
  rosterPages = 1;
  rosterPageFirst[0] = 0;
  for (int col = 0; col * ROSTER_ROWS < count; col++)
  {
    int width = 0;
    for (int row = 0; row < ROSTER_ROWS; row++)
    {
      int i = col * ROSTER_ROWS + row;
      if (i >= count)
      {
        break;
      }
      int16_t x1, y1;
      uint16_t w, h;
      cv.getTextBounds(rosterNames[i], 0, 0, &x1, &y1, &w, &h);
      if (x1 + (int)w > width)
      {
        width = x1 + (int)w;
      }
    }
    if (x > ROSTER_MARGIN_X && x + width > cv.width() - ROSTER_MARGIN_X)
    {
      rosterPageFirst[rosterPages++] = col;
      x = ROSTER_MARGIN_X;
    }
    rosterColX[col] = x;
    rosterColEnd[col] = x + width;
    x += width + ROSTER_COL_GAP;
    columns = col + 1;
  }
  cv.setTextWrap(true);
  rosterPageFirst[rosterPages] = columns;

  if (label != nullptr)
  {
    drawLabel(label, {0, 15, 15}, STYLE_LABEL_SMALL);
  }
  rosterLoaded = true;
  rosterStartMs = millis();
  rosterLastKey = 0;
  drawRosterFrame(0, 0);
}
