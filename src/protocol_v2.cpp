#include <Arduino.h>
#include <ArduinoJson.h>
#include "display.h"
#include "pilots.h"
#include "protocol_v2.h"

// True while the pilot roster is scrolling; the time display is drawn again once it ends
static bool rosterHold = false;

// Latest timer state from a "time" packet. The countdown is not stored as text: it is
// computed from the anchor each time it is needed, so it keeps running between packets.
struct ClockState
{
  bool valid;
  bool running;
  char sc[3];
  uint32_t anchorMs; // millis() when the packet was received
  int32_t anchorRm;  // Milliseconds left in the section at anchorMs
  int32_t frozenSt;  // Seconds left, used while paused
  int32_t offset;    // Seconds added to the countdown for display
  char hm[6];        // "HH:MM", time-of-day section only
  char round[4];
  char group[4];
  char flight[4];
  char task[50];
};

static ClockState clk = {};

// What was last drawn, so the display is only redrawn when something changes
static TimeInfo lastDrawn;
static bool haveDrawn = false;

// Preparation time: the display shows the pilot roster instead of the big countdown
static bool inPrep()
{
  return clk.valid && strcmp(clk.sc, "PT") == 0;
}

// Link health: "time" packets received against the number expected, over the last
// LINK_WINDOW_S complete seconds. The expected rate is the host's current rate (running: a
// ~3 Hz stream plus second boundaries; paused, time of day and announcement: 1 Hz) and is
// fixed per second as it starts, so a change of state does not distort the whole window.
static const int LINK_WINDOW_S = 10;
static const int LINK_RATE_RUNNING = 3; // Packets per second
static const int LINK_RATE_IDLE = 1;
static const int LINK_SLOTS = LINK_WINDOW_S + 1; // The window plus the current, partial second
static uint16_t linkRx[LINK_SLOTS];
static uint16_t linkExpected[LINK_SLOTS];
static uint32_t linkSecond = 0;
static bool linkStarted = false;

static void linkStartSecond(uint32_t sec)
{
  linkSecond = sec;
  linkRx[sec % LINK_SLOTS] = 0;
  linkExpected[sec % LINK_SLOTS] = clk.running ? LINK_RATE_RUNNING : LINK_RATE_IDLE;
}

// Moves to the second containing now; returns true if a new second has started
static bool linkRoll(uint32_t now)
{
  uint32_t sec = now / 1000;

  if (!linkStarted)
  {
    memset(linkRx, 0, sizeof(linkRx));
    memset(linkExpected, 0, sizeof(linkExpected));
    linkStarted = true;
    linkStartSecond(sec);
    return true;
  }
  if (sec == linkSecond)
  {
    return false;
  }
  if (sec - linkSecond > (uint32_t)LINK_SLOTS) // Long gap (or millis() wrapped): start over
  {
    memset(linkRx, 0, sizeof(linkRx));
    memset(linkExpected, 0, sizeof(linkExpected));
    linkStartSecond(sec);
    return true;
  }
  while (linkSecond != sec)
  {
    linkStartSecond(linkSecond + 1);
  }
  return true;
}

// Percentage of expected packets received in the last complete seconds; 0 until one has passed
static int linkPercent()
{
  uint32_t rx = 0;
  uint32_t expected = 0;

  for (int k = 1; k <= LINK_WINDOW_S; k++)
  {
    uint32_t slot = (linkSecond + LINK_SLOTS - k) % LINK_SLOTS;
    rx += linkRx[slot];
    expected += linkExpected[slot];
  }
  if (expected == 0)
  {
    return 0;
  }
  return rx >= expected ? 100 : (int)(rx * 100 / expected);
}

// Copies an int or string value as text; missing values and non-text become "-"
static void copyIdOrDash(JsonVariantConst v, char *dst, size_t size)
{
  if (v.is<int>())
  {
    snprintf(dst, size, "%d", v.as<int>());
  }
  else if (v.is<const char *>())
  {
    strlcpy(dst, v.as<const char *>(), size);
  }
  else
  {
    strlcpy(dst, "-", size);
  }
}

// Re-anchors the clock on a v2 "time" packet
static void handleTime(JsonObject d, uint32_t rxMs)
{
  strlcpy(clk.sc, d["sc"] | "ST", sizeof(clk.sc));

  if (strcmp(clk.sc, "TD") == 0)
  {
    // Time of day: not a countdown, only "hm" is present
    strlcpy(clk.hm, d["hm"] | "", sizeof(clk.hm));
    clk.running = false;
    clk.frozenSt = 0;
    clk.offset = 0;
    strlcpy(clk.round, "-", sizeof(clk.round));
    strlcpy(clk.group, "-", sizeof(clk.group));
    strlcpy(clk.flight, "-", sizeof(clk.flight));
    clk.task[0] = '\0';
    clk.valid = true;
    return;
  }

  clk.anchorMs = rxMs;
  clk.anchorRm = d["rm"] | 0;
  clk.running = d["run"] | false;
  clk.frozenSt = d["st"] | 0;
  clk.offset = d["of"] | 0;
  copyIdOrDash(d["r"], clk.round, sizeof(clk.round));
  copyIdOrDash(d["g"], clk.group, sizeof(clk.group));
  copyIdOrDash(d["f"], clk.flight, sizeof(clk.flight));
  strlcpy(clk.task, d["tn"] | "", sizeof(clk.task));
  clk.hm[0] = '\0';
  clk.valid = true;
}

// Builds what should be on screen at time now (millis())
static void buildTimeInfo(TimeInfo &t, uint32_t now)
{
  memset(&t, 0, sizeof(t));
  strlcpy(t.sc, clk.sc, sizeof(t.sc));
  strlcpy(t.timeOfDay, clk.hm, sizeof(t.timeOfDay));
  strlcpy(t.round, clk.round, sizeof(t.round));
  strlcpy(t.group, clk.group, sizeof(t.group));
  strlcpy(t.flight, clk.flight, sizeof(t.flight));
  strlcpy(t.task, clk.task, sizeof(t.task));

  // No countdown for time of day, and the announcement's st/rm are stale
  if (strcmp(clk.sc, "TD") == 0 || strcmp(clk.sc, "AN") == 0)
  {
    strlcpy(t.timeStr, "0000", sizeof(t.timeStr));
    return;
  }

  int32_t slot;
  int32_t toNext = 0; // Milliseconds until slot changes, while running
  if (clk.running)
  {
    int32_t remaining = clk.anchorRm - (int32_t)(now - clk.anchorMs);
    if (remaining < 0)
    {
      remaining = 0;
    }
    slot = (remaining + 999) / 1000; // Round up, as the host does
    if (slot >= 1)
    {
      toNext = remaining - (slot - 1) * 1000; // 1..1000
    }
  }
  else
  {
    slot = clk.frozenSt;
  }

  int32_t shown = slot + clk.offset;
  if (shown < 0)
  {
    shown = 0;
  }
  if (shown > 99 * 60 + 59)
  {
    shown = 99 * 60 + 59;
  }
  snprintf(t.timeStr, sizeof(t.timeStr), "%02d%02d", (int)(shown / 60), (int)(shown % 60));

  // Running (except in prep, which has no big clock): in the last CLOCK_ROLL_MS before the
  // digits change, describe the roll so it finishes just as the new digits are due. Each step
  // changes the TimeInfo, which makes protocolTick() redraw.
  int32_t raw = slot + clk.offset;
  if (toNext > 0 && toNext <= CLOCK_ROLL_MS && strcmp(clk.sc, "PT") != 0 && raw >= 1 && raw <= 99 * 60 + 59)
  {
    snprintf(t.nextTimeStr, sizeof(t.nextTimeStr), "%02d%02d", (int)((raw - 1) / 60), (int)((raw - 1) % 60));
    t.rollStep = 1 + (CLOCK_ROLL_MS - toNext) * CLOCK_ROLL_STEPS / CLOCK_ROLL_MS;
  }

  // Paused (except in prep): the frozen clock flashes, 0.5 s on then 0.5 s off. This changes
  // the TimeInfo every 0.5 s, which makes protocolTick() redraw.
  t.hideClock = !clk.running && strcmp(clk.sc, "PT") != 0 && (now / 500) % 2 == 1;
}

// Looks up the names for a p_list array and starts the roster
static void showRoster(JsonArray pilotList)
{
  const char *names[50];
  int count = 0;

  for (JsonVariant v : pilotList)
  {
    if (count >= (int)(sizeof(names) / sizeof(names[0])))
    {
      break;
    }
    int id = v.as<int>();
    const char *name = getPilotName(id);

    names[count++] = name;
  }
  // In prep the roster is the main display and the "Prep" label stays; otherwise it is a
  // temporary "Pilots" screen
  rosterBegin(names, count, inPrep() ? nullptr : "Pilots");
}

static void handlePacket(const char *json, uint32_t rxMs)
{
  Serial.println(json);

  JsonDocument doc;

  DeserializationError error = deserializeJson(doc, json);

  if (error)
  {
    return;
  }

  const char *type = doc["t"] | "";

  // p_defs: a batch of pilots, stored for later lookup by p_list
  if (strcmp(type, "p_defs") == 0)
  {
    for (JsonObject p : doc["d"].as<JsonArray>())
    {
      upsertPilot(p["id"] | 0, p["name"] | "");
    }
  }

  // p_list: scroll the pilot names. Outside prep the screen is held
  // until the roster has scrolled its set number of times; in prep it scrolls until prep ends
  if (strcmp(type, "p_list") == 0)
  {
    showRoster(doc["d"].as<JsonArray>());
    rosterHold = !inPrep();
    haveDrawn = false; // The roster replaced the time display
  }

  // time: re-anchor the clock; protocolTick() draws it
  if (strcmp(type, "time") == 0)
  {
    linkRoll(millis());
    linkRx[linkSecond % LINK_SLOTS]++;
    handleTime(doc["d"].as<JsonObject>(), rxMs);
  }
}

void protocolProcess(const char *json, uint32_t rxMs)
{
  digitalWrite(LED_BUILTIN, HIGH); // Activity indicator, on while a packet is processed
  handlePacket(json, rxMs);
  digitalWrite(LED_BUILTIN, LOW);
}

void protocolTick()
{
  sectionScrollTick(); // Before the roster hold, which returns early

  if (linkRoll(millis()))
  {
    drawStatusPixel(linkPercent());
  }

  bool prep = inPrep();
  if (prep)
  {
    rosterHold = false; // Prep owns the roster display
  }

  // While a temporary roster scrolls the clock keeps running but nothing else is drawn
  if (rosterHold)
  {
    if (rosterTick(false))
    {
      return;
    }
    rosterHold = false;
    haveDrawn = false;
  }

  if (!clk.valid)
  {
    return;
  }

  TimeInfo t;
  buildTimeInfo(t, millis());
  if (!haveDrawn || memcmp(&t, &lastDrawn, sizeof(t)) != 0)
  {
    drawTime(t);
    lastDrawn = t;
    haveDrawn = true;
  }

  // Announcement: the task name scrolls continuously, independently of the redraw
  announceTick();
  groupTaskTick();

  // In prep the roster scrolls continuously, independently of the once-a-second redraw
  if (prep)
  {
    prepLabelTick();
    rosterTick(true);
  }
}
