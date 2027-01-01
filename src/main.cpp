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

char rawSerialData[250] = "";
char time_s[5] = "";
char r_num[2] = "";
char g_let[2] = "";
char f_num[2] = "";
char sect[30] = "";
char task_name[50] = "";
char timepart[7] = "";
struct Pilot
{
  int id;
  char name[40];
};

Pilot pilots[50];
int pilotCount = 0;

MatrixPanel_I2S_DMA *matrix = nullptr;

// Virtual 160x64 display built on top of the physical panel chain in setup()
VirtualMatrixPanel *dma_display = nullptr;

// Off-screen canvases, blitted to the display at fixed offsets
GFXcanvas16 canvas_time(160, 46);       // Time / pilot roster block at (0,18)
GFXcanvas16 canvas_time_type(56, 17);   // Section label (Work, Prep, ...) at (0,0)
GFXcanvas16 canvas_group_task(104, 17); // Round/group/flight and task name at (56,0)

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

// ESP-NOW receive callback: parses the JSON packet and redraws the display
void OnDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len)
{

  digitalWrite(LED_BUILTIN, HIGH); // Activity indicator; cleared at the end of the "time" handler
  memcpy(rawSerialData, incomingData, len);
  rawSerialData[len] = '\0';

  Serial.println(rawSerialData);

  JsonDocument doc;

  DeserializationError error = deserializeJson(doc, rawSerialData);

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

    int id = d["id"] | 0;
    const char *name = d["name"] | "";

    pilots[pilotCount].id = id;

    strncpy(pilots[pilotCount].name, name,
            sizeof(pilots[pilotCount].name) - 1);

    pilots[pilotCount].name[sizeof(pilots[pilotCount].name) - 1] = '\0';

    pilotCount++;
  }

  // p_list: draw the pilot names (and echo them to Serial), then hold the screen for 25 s
  if (strcmp(type, "p_list") == 0)
  {

    JsonArray pilotList = doc["d"].as<JsonArray>();

    Serial.println("Pilot List:");

    int pilotlisty = 0;
    canvas_time.fillScreen(0x0000);
    canvas_time.setFont();
    canvas_time.setTextSize(1);
    canvas_time.setTextColor(dma_display->color444(15, 15, 15));
    for (JsonVariant v : pilotList)
    {

      int id = v.as<int>();

      Serial.print(id);
      Serial.print(" -> ");

      Serial.println(getPilotName(id));

      canvas_time.setCursor(2, pilotlisty); // Default font: cursor is top-left of the text
      canvas_time.print(getPilotName(id));
      pilotlisty += 8;
    }
    canvas_time_type.fillScreen(0x0000);
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);
    canvas_time_type.setTextColor(dma_display->color444(0, 15, 15));
    canvas_time_type.print("Pilots");
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
    delay(25000);
  }

  // time: parse fields, then draw group/task and section/time
  if (strcmp(type, "time") == 0)
  {

    JsonObject d = doc["d"].as<JsonObject>();

    strcpy(timepart, d["time_s"] | "");
    snprintf(r_num, sizeof(r_num), "%d", d["r_num"] | 0);
    strcpy(g_let, d["g_let"] | "");
    snprintf(f_num, sizeof(f_num), "%d", d["f_num"] | 0);
    strcpy(sect, d["sect"] | "");
    strcpy(task_name, d["task_name"] | "");
    // Drop the fixed 13-character prefix from the task name
    memmove(task_name, task_name + 13, strlen(task_name + 13) + 1);
    // Convert "MM:SS" to "MMSS" (the colon is drawn separately as two dots)
    time_s[0] = timepart[0];
    time_s[1] = timepart[1];
    time_s[2] = timepart[3];
    time_s[3] = timepart[4];
    time_s[4] = '\0';

    // Group/task area (56,0)
    // Task "Superfly" (idle): blank
    if (strcmp(task_name, "Superfly") == 0)
    {
      canvas_group_task.fillScreen(0x0000);
      dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
    }
    // Flight 1: always show "Round-n Group-x" and the task name
    else if (strcmp(f_num, "1") == 0)
    {
      canvas_group_task.fillScreen(0x0000);
      canvas_group_task.setFont();
      canvas_group_task.setTextSize(1);
      canvas_group_task.setCursor(0, 1);
      canvas_group_task.setTextColor(dma_display->color444(15, 15, 15));
      canvas_group_task.print("Round-");
      canvas_group_task.print(r_num);
      canvas_group_task.print(" Group-");
      canvas_group_task.print(g_let);
      canvas_group_task.setCursor(0, 9);
      canvas_group_task.setTextColor(dma_display->color444(15, 15, 15));
      canvas_group_task.print(task_name);
      dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
    }
    // Later flights: alternate by the last seconds digit:
    // 4 = "RO-n GR-x FL-n" + task name, 9 = "Flight n", otherwise blank
    else
    {
      if (time_s[3] == '4')
      {
        canvas_group_task.fillScreen(0x0000);
        canvas_group_task.setFont();
        canvas_group_task.setTextSize(1);
        canvas_group_task.setCursor(0, 1);
        canvas_group_task.setTextColor(dma_display->color444(15, 15, 15));
        canvas_group_task.print("RO-");
        canvas_group_task.print(r_num);
        canvas_group_task.print(" GR-");
        canvas_group_task.print(g_let);
        canvas_group_task.print(" FL-");
        canvas_group_task.print(f_num);
        canvas_group_task.setCursor(0, 9);
        canvas_group_task.setTextColor(dma_display->color444(15, 15, 15));
        canvas_group_task.print(task_name);
        dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
      }
      else if (time_s[3] == '9')
      {
        canvas_group_task.fillScreen(0x0000);
        canvas_group_task.setFont(&FreeSansBold9pt7b);
        canvas_group_task.setTextSize(1);
        canvas_group_task.setCursor(10, 13);
        canvas_group_task.setTextColor(dma_display->color444(15, 15, 15));
        canvas_group_task.print("Flight ");
        canvas_group_task.print(f_num);
        dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
      }
      else
      {
        canvas_group_task.fillScreen(0x0000);
        dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
      }
    }

    // Section label (0,0) and time (0,18)
    // Section "Superfly": label shows the time as MM:SS, body shows the text "Superfly"
    if (strcmp(sect, "Superfly") == 0)
    {
      // Time Type canvas
      canvas_time_type.fillScreen(0x0000);
      canvas_time_type.setFont(&FreeSansBold9pt7b);
      canvas_time_type.setTextSize(1);
      canvas_time_type.setCursor(1, 14);
      canvas_time_type.setTextColor(dma_display->color444(0, 0, 15));
      canvas_time_type.print(time_s[0]);
      canvas_time_type.print(time_s[1]);
      canvas_time_type.print(':');
      canvas_time_type.print(time_s[2]);
      canvas_time_type.print(time_s[3]);
      dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

      // Time canvas
      canvas_time.setFont(&FreeSansBold18pt7b);
      canvas_time.setTextSize(1);
      canvas_time.setTextColor(dma_display->color444(15, 15, 0));
      canvas_time.fillScreen(0x0000); // Clear canvas (not display)
      canvas_time.setCursor(8, 30);   // Pos. is BASE LINE when using fonts!
      canvas_time.print("Superfly");
      dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
    }

    // Landing Window
    else if (strcmp(sect, "Landing Window") == 0)
    {
      // Time Type canvas
      canvas_time_type.fillScreen(dma_display->color444(0, 0, 0)); // Clear canvas (not display)
      canvas_time_type.setFont(&FreeSansBold9pt7b);
      canvas_time_type.setTextSize(1);
      canvas_time_type.setCursor(1, 14);
      canvas_time_type.setTextColor(dma_display->color444(15, 15, 0));
      canvas_time_type.print("Land");
      dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

      // Time canvas
      canvas_time.setFont(&FreeMonoBold18pt7b);
      canvas_time.setTextSize(2);
      canvas_time.setTextColor(dma_display->color444(15, 15, 0));
      canvas_time.fillScreen(0x0000); // Clear canvas (not display)
      canvas_time.fillCircle(80, 31, 2, (dma_display->color444(15, 15, 0)));
      canvas_time.fillCircle(80, 14, 2, (dma_display->color444(15, 15, 0)));
      canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
      canvas_time.print(time_s);
      dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
    }

    // Working Time
    else if (strcmp(sect, "Working Time") == 0)
    {
      // Time Type canvas
      canvas_time_type.fillScreen(dma_display->color444(0, 0, 0)); // Clear canvas (not display)
      canvas_time_type.setFont(&FreeSansBold9pt7b);
      canvas_time_type.setTextSize(1);
      canvas_time_type.setCursor(1, 14);
      canvas_time_type.setTextColor(dma_display->color444(0, 15, 0));
      canvas_time_type.print("Work ");
      dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

      // Time canvas
      canvas_time.setFont(&FreeMonoBold18pt7b);
      canvas_time.setTextSize(2);
      canvas_time.setTextColor(dma_display->color444(0, 15, 0));
      canvas_time.fillScreen(0x0000); // Clear canvas (not display)
      canvas_time.fillCircle(80, 31, 2, (dma_display->color444(0, 15, 0)));
      canvas_time.fillCircle(80, 14, 2, (dma_display->color444(0, 15, 0)));
      canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
      canvas_time.print(time_s);
      dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
    }

    // No Fly Time
    else if (strcmp(sect, "No Fly Time") == 0)
    {
      // Time Type canvas
      canvas_time_type.fillScreen(dma_display->color444(0, 0, 0)); // Clear canvas (not display)
      canvas_time_type.setFont(&FreeSansBold9pt7b);
      canvas_time_type.setTextSize(1);
      canvas_time_type.setCursor(1, 14);
      canvas_time_type.setTextColor(dma_display->color444(15, 0, 0));
      canvas_time_type.print("NoFly");
      dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

      // Time canvas
      canvas_time.setFont(&FreeMonoBold18pt7b);
      canvas_time.setTextSize(2);
      canvas_time.setTextColor(dma_display->color444(15, 0, 0));
      canvas_time.fillScreen(0x0000); // Clear canvas (not display)
      canvas_time.fillCircle(80, 31, 2, (dma_display->color444(15, 0, 0)));
      canvas_time.fillCircle(80, 14, 2, (dma_display->color444(15, 0, 0)));
      canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
      canvas_time.print(time_s);
      dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
    }

    // Preparation Time
    else if (strcmp(sect, "Preparation Time") == 0)
    {
      // Time Type canvas
      canvas_time_type.fillScreen(dma_display->color444(0, 0, 0)); // Clear canvas (not display)
      canvas_time_type.setFont(&FreeSansBold9pt7b);
      canvas_time_type.setTextSize(1);
      canvas_time_type.setCursor(1, 14);
      canvas_time_type.setTextColor(dma_display->color444(0, 15, 15));
      canvas_time_type.print("Prep");
      dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

      // Time canvas
      canvas_time.setFont(&FreeMonoBold18pt7b);
      canvas_time.setTextSize(2);
      canvas_time.setTextColor(dma_display->color444(0, 15, 15));
      canvas_time.fillScreen(0x0000); // Clear canvas (not display)
      canvas_time.fillCircle(80, 31, 2, (dma_display->color444(0, 15, 15)));
      canvas_time.fillCircle(80, 14, 2, (dma_display->color444(0, 15, 15)));
      canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
      canvas_time.print(time_s);
      dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
    }

    // Waiting for next group: at 0000 show a red 0000 with no label
    else if (strcmp(sect, "Waiting for next group") == 0)
    {

      if (strcmp(time_s, "0000") == 0)
      {
        // Time Type canvas
        canvas_time_type.fillScreen(dma_display->color444(0, 0, 0)); // Clear canvas (not display)
        dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

        // Time canvas
        canvas_time.setFont(&FreeMonoBold18pt7b);
        canvas_time.setTextSize(2);
        canvas_time.setTextColor(dma_display->color444(15, 0, 0));
        canvas_time.fillScreen(0x0000); // Clear canvas (not display)
        canvas_time.fillCircle(80, 31, 2, (dma_display->color444(15, 0, 0)));
        canvas_time.fillCircle(80, 14, 2, (dma_display->color444(15, 0, 0)));
        canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
        canvas_time.print("0000");
        dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
      }
      else
      {
        // Time Type canvas
        canvas_time_type.fillScreen(dma_display->color444(0, 0, 0)); // Clear canvas (not display)
        canvas_time_type.setFont(&FreeSansBold9pt7b);
        canvas_time_type.setTextSize(1);
        canvas_time_type.setCursor(1, 14);
        canvas_time_type.setTextColor(dma_display->color444(15, 15, 15));
        canvas_time_type.print("Wait ");
        dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

        // Time canvas
        canvas_time.setFont(&FreeMonoBold18pt7b);
        canvas_time.setTextSize(2);
        canvas_time.setTextColor(dma_display->color444(15, 0, 15));
        canvas_time.fillScreen(0x0000); // Clear canvas (not display)
        canvas_time.fillCircle(80, 31, 2, (dma_display->color444(15, 0, 15)));
        canvas_time.fillCircle(80, 14, 2, (dma_display->color444(15, 0, 15)));
        canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
        canvas_time.print(time_s);
        dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
      }
    }

    // Announcement in progress: "Speak" label, "Superfly" body
    else if (strcmp(sect, "Announcement in progress") == 0)
    {
      // Time Type canvas
      canvas_time_type.fillScreen(dma_display->color444(0, 0, 0)); // Clear canvas (not display)
      canvas_time_type.setFont(&FreeSansBold9pt7b);
      canvas_time_type.setTextSize(1);
      canvas_time_type.setCursor(1, 14);
      canvas_time_type.setTextColor(dma_display->color444(15, 15, 15));
      canvas_time_type.print("Speak");
      dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

      // Time canvas
      canvas_time.setFont(&FreeSansBold18pt7b);
      canvas_time.setTextSize(1);
      canvas_time.setTextColor(dma_display->color444(15, 15, 15));
      canvas_time.fillScreen(0x0000); // Clear canvas (not display)
      canvas_time.setCursor(8, 30);   // Pos. is BASE LINE when using fonts!
      canvas_time.print("Superfly");
      dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
    }

    // Test Flying Time
    else if (strcmp(sect, "Test Flying Time") == 0)
    {
      // Time Type canvas
      canvas_time_type.fillScreen(dma_display->color444(0, 0, 0)); // Clear canvas (not display)
      canvas_time_type.setFont(&FreeSansBold9pt7b);
      canvas_time_type.setTextSize(1);
      canvas_time_type.setCursor(1, 14);
      canvas_time_type.setTextColor(dma_display->color444(15, 15, 7));
      canvas_time_type.print("Test");
      dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

      // Time canvas
      canvas_time.setFont(&FreeMonoBold18pt7b);
      canvas_time.setTextSize(2);
      canvas_time.setTextColor(dma_display->color444(15, 15, 7));
      canvas_time.fillScreen(0x0000); // Clear canvas (not display)
      canvas_time.fillCircle(80, 31, 2, (dma_display->color444(15, 15, 7)));
      canvas_time.fillCircle(80, 14, 2, (dma_display->color444(15, 15, 7)));
      canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
      canvas_time.print(time_s);
      dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
    }

    // Time of day: "HH:MM" in the label area, "Superfly" body
    else if (strcmp(sect, "Actual Time HH:MM") == 0)
    {
      // Time Type canvas
      canvas_time_type.fillScreen(dma_display->color444(0, 0, 0)); // Clear canvas (not display)
      canvas_time_type.setFont(&FreeSansBold9pt7b);
      canvas_time_type.setTextSize(1);
      canvas_time_type.setCursor(1, 14);
      canvas_time_type.setTextColor(dma_display->color444(15, 15, 15));
      canvas_time_type.print(timepart);
      dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

      // Time canvas
      canvas_time.setFont(&FreeSansBold18pt7b);
      canvas_time.setTextSize(1);
      canvas_time.setTextColor(dma_display->color444(15, 15, 15));
      canvas_time.fillScreen(0x0000); // Clear canvas (not display)
      canvas_time.setCursor(8, 30);   // Pos. is BASE LINE when using fonts!
      canvas_time.print("Superfly");
      dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
    }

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
  canvas_time.setFont(&FreeSansBold18pt7b);
  canvas_time.setTextSize(1);
  canvas_time.setTextColor(dma_display->color444(15, 15, 15));
  canvas_time.fillScreen(0x0000); // Clear canvas (not display)
  canvas_time.setCursor(8, 30);   // Pos. is BASE LINE when using fonts!
  canvas_time.print("Superfly");
  dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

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
}
