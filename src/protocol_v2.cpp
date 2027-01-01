#include <Arduino.h>
#include <ArduinoJson.h>
#include "display.h"
#include "pilots.h"
#include "protocol_v2.h"

// How long the pilot roster stays on screen before the time display is drawn again
#define ROSTER_HOLD_MS 25000
static bool rosterHold = false;
static uint32_t rosterHoldUntil = 0;

// Latest timer state from a "time" packet. The countdown is not stored as text: it is
// computed from the anchor each time it is needed, so it keeps running between packets.
struct ClockState
{
  bool valid;
  bool running;
  char sc[3];
  uint32_t anchorMs;  // millis() when the packet was received
  int32_t anchorRm;   // Milliseconds left in the section at anchorMs
  int32_t frozenSt;   // Seconds left, used while paused
  int32_t offset;     // Seconds added to the countdown for display
  char hm[6];         // "HH:MM", time-of-day section only
  char round[4];
  char group[4];
  char flight[4];
  char task[50];
};

static ClockState clk = {};

// What was last drawn, so the display is only redrawn when something changes
static TimeInfo lastDrawn;
static bool haveDrawn = false;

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
  if (clk.running)
  {
    int32_t remaining = clk.anchorRm - (int32_t)(now - clk.anchorMs);
    if (remaining < 0)
    {
      remaining = 0;
    }
    slot = (remaining + 999) / 1000; // Round up, as the host does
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
}

// Looks up the names for a p_list array, echoes them to Serial and draws them
static void showRoster(JsonArray pilotList)
{
  const char *names[50];
  int count = 0;

  Serial.println("Pilot List:");
  for (JsonVariant v : pilotList)
  {
    if (count >= (int)(sizeof(names) / sizeof(names[0])))
    {
      break;
    }
    int id = v.as<int>();
    const char *name = getPilotName(id);

    Serial.print(id);
    Serial.print(" -> ");
    Serial.println(name);

    names[count++] = name;
  }
  drawRoster(names, count);
}

static void handlePacket(const char *json, uint32_t rxMs)
{
  Serial.println(json);

  JsonDocument doc;

  DeserializationError error = deserializeJson(doc, json);

  if (error)
  {
    Serial.print("deserializeJson() failed: ");
    Serial.println(error.c_str());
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

  // p_list: draw the pilot names (and echo them to Serial), then hold the screen for 25 s
  if (strcmp(type, "p_list") == 0)
  {
    showRoster(doc["d"].as<JsonArray>());
    rosterHold = true;
    rosterHoldUntil = millis() + ROSTER_HOLD_MS;
    haveDrawn = false; // The roster replaced the time display
  }

  // time: re-anchor the clock; protocolTick() draws it
  if (strcmp(type, "time") == 0)
  {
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
  if (!clk.valid)
  {
    return;
  }

  // While the roster is held the clock keeps running but nothing is drawn
  if (rosterHold)
  {
    if ((int32_t)(millis() - rosterHoldUntil) < 0)
    {
      return;
    }
    rosterHold = false;
    haveDrawn = false;
  }

  TimeInfo t;
  buildTimeInfo(t, millis());
  if (haveDrawn && memcmp(&t, &lastDrawn, sizeof(t)) == 0)
  {
    return;
  }

  drawTime(t);
  lastDrawn = t;
  haveDrawn = true;
}
