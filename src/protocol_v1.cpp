#include <Arduino.h>
#include <ArduinoJson.h>
#include "display.h"
#include "pilots.h"
#include "protocol_v1.h"

// How long the pilot roster stays on screen before time packets are drawn again
#define ROSTER_HOLD_MS 25000
static bool rosterHold = false;
static uint32_t rosterHoldUntil = 0;

// Copies the fields of a v1 "time" packet into t
static void parseTime(JsonObject d, TimeInfo &t)
{
  memset(&t, 0, sizeof(t));
  strlcpy(t.timeOfDay, d["time_s"] | "", sizeof(t.timeOfDay));
  snprintf(t.round, sizeof(t.round), "%d", d["r_num"] | 0);
  strlcpy(t.group, d["g_let"] | "", sizeof(t.group));
  snprintf(t.flight, sizeof(t.flight), "%d", d["f_num"] | 0);
  strlcpy(t.sect, d["sect"] | "", sizeof(t.sect));
  strlcpy(t.task, d["task_name"] | "", sizeof(t.task));
  // Drop the fixed 13-character prefix from the task name (shorter names have no prefix and are kept)
  const size_t TASK_PREFIX_LEN = 13;
  if (strlen(t.task) >= TASK_PREFIX_LEN)
  {
    memmove(t.task, t.task + TASK_PREFIX_LEN, strlen(t.task + TASK_PREFIX_LEN) + 1);
  }
  // Convert "MM:SS" to "MMSS" (the colon is drawn separately as two dots)
  if (strlen(t.timeOfDay) >= 5)
  {
    t.timeStr[0] = t.timeOfDay[0];
    t.timeStr[1] = t.timeOfDay[1];
    t.timeStr[2] = t.timeOfDay[3];
    t.timeStr[3] = t.timeOfDay[4];
  }
  else
  {
    strlcpy(t.timeStr, "0000", sizeof(t.timeStr));
  }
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

static void handlePacket(const char *json)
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

  // p_def: store one pilot for later lookup by p_list
  if (strcmp(type, "p_def") == 0)
  {
    JsonObject d = doc["d"];
    upsertPilot(d["id"] | 0, d["name"] | "");
  }

  // p_list: draw the pilot names (and echo them to Serial), then hold the screen for 25 s
  if (strcmp(type, "p_list") == 0)
  {
    showRoster(doc["d"].as<JsonArray>());
    rosterHold = true;
    rosterHoldUntil = millis() + ROSTER_HOLD_MS;
  }

  // time: parse fields, then draw (skipped while the roster is held)
  if (strcmp(type, "time") == 0)
  {
    if (rosterHold && (int32_t)(millis() - rosterHoldUntil) < 0)
    {
      return;
    }
    rosterHold = false;

    TimeInfo t;
    parseTime(doc["d"].as<JsonObject>(), t);
    drawTime(t);
  }
}

void protocolProcess(const char *json, uint32_t rxMs)
{
  (void)rxMs; // v1 has no use for it
  digitalWrite(LED_BUILTIN, HIGH); // Activity indicator, on while a packet is processed
  handlePacket(json);
  digitalWrite(LED_BUILTIN, LOW);
}
