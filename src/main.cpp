#include <Arduino.h>
#define PIXEL_COLOR_DEPTH_BITS 3
#include <ESP32-VirtualMatrixPanel-I2S-DMA.h>
#include <Adafruit_GFX.h>
#include <esp_now.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <ArduinoJson.h>
#include <Fonts/FreeMonoBold18pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>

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

HUB75_I2S_CFG::i2s_pins _pins = {R1_PIN, G1_PIN, B1_PIN, R2_PIN, G2_PIN, B2_PIN, A_PIN, B_PIN, C_PIN, D_PIN, E_PIN, LAT_PIN, OE_PIN, CLK_PIN};

// ESP-NOW callbacks run in the Wi-Fi task, so they only queue the raw packet.
// loop() does the parsing and drawing.
#define PACKET_MAX 250 // Longest JSON payload accepted (v2 packets reach 235 bytes)
#define QUEUE_SIZE 16

struct Packet
{
  char data[PACKET_MAX + 1]; // NUL-terminated
};

Packet packetQueue[QUEUE_SIZE];
volatile uint8_t queueHead = 0; // Written only by the callback
volatile uint8_t queueTail = 0; // Written only by loop()

// How long the pilot roster stays on screen before time packets are drawn again
#define ROSTER_HOLD_MS 25000
bool rosterHold = false;
uint32_t rosterHoldUntil = 0;

struct Pilot
{
  int id;
  char name[40];
};

Pilot pilots[50];
int pilotCount = 0;

// Adds a pilot, or updates the name if the id is already stored. Ignored when full.
void upsertPilot(int id, const char *name)
{
  Pilot *p = nullptr;
  for (int i = 0; i < pilotCount; i++)
  {
    if (pilots[i].id == id)
    {
      p = &pilots[i];
      break;
    }
  }

  if (p == nullptr)
  {
    if (pilotCount >= (int)(sizeof(pilots) / sizeof(pilots[0])))
    {
      return;
    }
    p = &pilots[pilotCount++];
    p->id = id;
  }

  strncpy(p->name, name, sizeof(p->name) - 1);
  p->name[sizeof(p->name) - 1] = '\0';
}

MatrixPanel_I2S_DMA *matrix = nullptr;

// Virtual 160x64 display built on top of the physical panel chain in setup()
VirtualMatrixPanel *dma_display = nullptr;

// Off-screen canvases, blitted to the display at fixed offsets
GFXcanvas16 canvas_time(160, 46);       // Time / pilot roster block at (0,18)
GFXcanvas16 canvas_time_type(56, 17);   // Section label (Work, Prep, ...) at (0,0)
GFXcanvas16 canvas_group_task(104, 17); // Round/group/flight and task name at (56,0)

// Fields of a v1 "time" packet, as used for drawing
struct TimeInfo
{
  char timeOfDay[7]; // "HH:MM" or "MM:SS" exactly as sent
  char timeStr[5];   // "MMSS": timeOfDay without the colon
  char round[2];
  char group[2];
  char flight[2];
  char sect[30];
  char task[50];
};

const char *getPilotName(int id)
{

  for (int i = 0; i < pilotCount; i++)
  {

    if (pilots[i].id == id)
    {
      return pilots[i].name;
    }
  }

  return "Unknown";
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

struct Rgb
{
  uint8_t r, g, b; // 0-15 per channel, as used by color444()
};

const Rgb WHITE = {15, 15, 15};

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
  const char *label;   // used when labelKind == Text
  Rgb labelColour;
  const char *splash;  // nullptr: draw the countdown; otherwise draw this text instead
  Rgb bodyColour;
};

const char *SECT_WAITING = "Waiting for next group";

const SectionStyle SECTIONS[] = {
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
const SectionStyle WAITING_ZERO = {"", LabelKind::None, nullptr, WHITE, nullptr, {15, 0, 0}};

// Returns nullptr for unknown sections (nothing is drawn)
const SectionStyle *findSectionStyle(const TimeInfo &t)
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

uint16_t colour(const Rgb &c)
{
  return dma_display->color444(c.r, c.g, c.b);
}

void blit(GFXcanvas16 &canvas, int x, int y)
{
  dma_display->drawRGBBitmap(x, y, canvas.getBuffer(), canvas.width(), canvas.height());
}

// "Superfly" splash text in the time block
void drawSplash(const char *text, const Rgb &c)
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
void drawClock(const char *timeStr, const Rgb &c)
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

void drawLabel(const char *text, const Rgb &c)
{
  canvas_time_type.fillScreen(0x0000);
  canvas_time_type.setFont(&FreeSansBold9pt7b);
  canvas_time_type.setTextSize(1);
  canvas_time_type.setCursor(1, 14);
  canvas_time_type.setTextColor(colour(c));
  canvas_time_type.print(text);
  blit(canvas_time_type, 0, 0);
}

void clearLabel()
{
  canvas_time_type.fillScreen(0x0000);
  blit(canvas_time_type, 0, 0);
}

// Section label at (0,0) and time block at (0,18)
void drawSection(const TimeInfo &t)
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
void drawGroupTaskLines(const char *line1, const char *task)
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
void drawGroupTask(const TimeInfo &t)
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

// "Pilots" label plus one pilot name per line, in flying order
void drawRoster(JsonArray pilotList)
{
  Serial.println("Pilot List:");

  int y = 0;
  canvas_time.fillScreen(0x0000);
  canvas_time.setFont();
  canvas_time.setTextSize(1);
  canvas_time.setTextColor(colour(WHITE));
  for (JsonVariant v : pilotList)
  {
    int id = v.as<int>();

    Serial.print(id);
    Serial.print(" -> ");
    Serial.println(getPilotName(id));

    canvas_time.setCursor(2, y); // Default font: cursor is top-left of the text
    canvas_time.print(getPilotName(id));
    y += 8;
  }
  drawLabel("Pilots", {0, 15, 15});
  blit(canvas_time, 0, 18);
}

// ---------------------------------------------------------------------------
// Packet handling
// ---------------------------------------------------------------------------

// Copies the fields of a v1 "time" packet into t
void parseTime(JsonObject d, TimeInfo &t)
{
  strcpy(t.timeOfDay, d["time_s"] | "");
  snprintf(t.round, sizeof(t.round), "%d", d["r_num"] | 0);
  strcpy(t.group, d["g_let"] | "");
  snprintf(t.flight, sizeof(t.flight), "%d", d["f_num"] | 0);
  strcpy(t.sect, d["sect"] | "");
  strcpy(t.task, d["task_name"] | "");
  // Drop the fixed 13-character prefix from the task name
  memmove(t.task, t.task + 13, strlen(t.task + 13) + 1);
  // Convert "MM:SS" to "MMSS" (the colon is drawn separately as two dots)
  t.timeStr[0] = t.timeOfDay[0];
  t.timeStr[1] = t.timeOfDay[1];
  t.timeStr[2] = t.timeOfDay[3];
  t.timeStr[3] = t.timeOfDay[4];
  t.timeStr[4] = '\0';
}

// ESP-NOW receive callback: copies the packet into the queue and returns
void OnDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len)
{
  if (len <= 0 || len > PACKET_MAX)
  {
    return;
  }

  uint8_t next = (queueHead + 1) % QUEUE_SIZE;
  if (next == queueTail)
  {
    return; // Queue full: drop the packet
  }

  memcpy(packetQueue[queueHead].data, incomingData, len);
  packetQueue[queueHead].data[len] = '\0';
  __sync_synchronize(); // Make the data visible before publishing the slot
  queueHead = next;
}

// Parses one JSON packet and updates the display
void processPacket(const char *json)
{
  digitalWrite(LED_BUILTIN, HIGH); // Activity indicator; cleared at the end of the "time" handler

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
    drawRoster(doc["d"].as<JsonArray>());
    rosterHold = true;
    rosterHoldUntil = millis() + ROSTER_HOLD_MS;
  }

  // time: parse fields, then draw group/task and section/time (skipped while the roster is held)
  if (strcmp(type, "time") == 0)
  {
    if (rosterHold && (int32_t)(millis() - rosterHoldUntil) < 0)
    {
      return;
    }
    rosterHold = false;

    TimeInfo t;
    parseTime(doc["d"].as<JsonObject>(), t);

    drawGroupTask(t);
    drawSection(t);

    digitalWrite(LED_BUILTIN, LOW); // Clear activity indicator
  }
}

void setup()
{

  Serial.begin(19200);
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

  // Display Setup
  matrix = new MatrixPanel_I2S_DMA(mxconfig);

  matrix->begin();
  matrix->setBrightness8(255); // 0-255
  matrix->clearScreen();

  // Wrap the physical panel chain in a virtual 160x64 display
  dma_display = new VirtualMatrixPanel((*matrix), NUM_ROWS, NUM_COLS, PANEL_RES_X, PANEL_RES_Y, VIRTUAL_MATRIX_CHAIN_TYPE);

  // Show "Superfly" on startup
  drawSplash("Superfly", WHITE);

  // Set device as a Wi-Fi Station
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();

  // Force ESP-NOW channel 4 (must match the transmitter)
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);

  uint8_t primary;
  wifi_second_chan_t second;
  esp_wifi_get_channel(&primary, &second);
  Serial.print("WiFi channel: ");
  Serial.println(primary);
  Serial.print("MAC: ");
  Serial.println(WiFi.macAddress());

  // Init ESP-NOW
  if (esp_now_init() == ESP_OK)
  {
    Serial.println("ESPNow Init Success");
  }
  else
  {
    Serial.println("ESPNow Init Failed");
  }

  // Register the receive callback (registered even if init failed)
  esp_now_register_recv_cb(OnDataRecv);
}

void loop()
{
  if (queueTail == queueHead)
  {
    return;
  }

  processPacket(packetQueue[queueTail].data);
  queueTail = (queueTail + 1) % QUEUE_SIZE;
}
