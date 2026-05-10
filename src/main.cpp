#include <Arduino.h>
#define PIXEL_COLOR_DEPTH_BITS 3
//#include <ESP32-HUB75-MatrixPanel-I2S-DMA.h>
#include <ESP32-VirtualMatrixPanel-I2S-DMA.h>
#include <Adafruit_GFX.h>
#include <esp_now.h>
#include <WiFi.h>
#include <ArduinoJson.h>
#include <Fonts/FreeMonoBold18pt7b.h>
#include <Fonts/FreeMonoBold9pt7b.h>
#include <Fonts/FreeMono9pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>


#define PANEL_RES_X 32      // Number of pixels wide of each INDIVIDUAL panel module. 
#define PANEL_RES_Y 32     // Number of pixels tall of each INDIVIDUAL panel module.
//#define PANEL_CHAIN 4      // Total number of panels chained one to another
#define NUM_ROWS 2 // Number of rows of chained INDIVIDUAL PANELS
#define NUM_COLS 5 // Number of INDIVIDUAL PANELS per ROW

#define PANEL_CHAIN NUM_ROWS*NUM_COLS    // total number of panels chained one to another

#define VIRTUAL_MATRIX_CHAIN_TYPE CHAIN_BOTTOM_RIGHT_UP

#define VPANEL_W PANEL_RES_X*NUM_COLS // Kosso: All Pattern files have had the MATRIX_WIDTH and MATRIX_HEIGHT replaced by these.
#define VPANEL_H PANEL_RES_Y*NUM_ROWS //

#define R1_PIN 42
#define G1_PIN 41
#define B1_PIN 40
#define R2_PIN 38
#define G2_PIN 39
#define B2_PIN 37
#define A_PIN  45
#define B_PIN  36
#define C_PIN  48
#define D_PIN  35
#define E_PIN  21 
#define LAT_PIN 47
#define OE_PIN  14
#define CLK_PIN 2

HUB75_I2S_CFG::i2s_pins _pins={R1_PIN, G1_PIN, B1_PIN, R2_PIN, G2_PIN, B2_PIN, A_PIN, B_PIN, C_PIN, D_PIN, E_PIN, LAT_PIN, OE_PIN, CLK_PIN};

char rawSerialData[250] = "";
char type[7] = "";
char slot_time[10] = "";
char no_fly[5] = "";
char time_s[5] = "";
char r_num[2] = "";
char g_let[2] = "";
char f_num[2] = "";
char sect[30] = "";
char task_name[50] = "";
char timepart[7] = "";
struct Pilot {
  int id;
  char name[40];
};

Pilot pilots[50];
int pilotCount = 0;

char timeTypeIn[3] = "";
char timeType[17] = "";
char groupChr[3] = "";
char roundChr[3] = "";
char flightChr[3] = "";
char taskChr[25] = "";
int timecount = 0;
//char strbright[4] = "255";
//int bright = 200;
//MatrixPanel_I2S_DMA::setPanelBrightness(uint8_t b)
//MatrixPanel_I2S_DMA dma_display;
MatrixPanel_I2S_DMA *matrix = nullptr;

// placeholder for the virtual display object
VirtualMatrixPanel  *dma_display = nullptr;

//Setup display canvases
GFXcanvas16 canvas_time(160, 46); // Time Block Canvas
GFXcanvas16 canvas_time_type(56, 17); // Time Time Type W T P X 
GFXcanvas16 canvas_group_task(104, 17); // Time Time Type W T P X

// Functions
const char* getPilotName(int id) {

  for (int i = 0; i < pilotCount; i++) {

    if (pilots[i].id == id) {
      return pilots[i].name;
    }
  }

  return "Unknown";
}

// Callback function that will be executed when data is received
void OnDataRecv(uint8_t * mac, uint8_t *incomingData, uint8_t len) {

  digitalWrite(LED_BUILTIN, HIGH); //switch LED off
  memcpy(rawSerialData, incomingData, len);
  rawSerialData[len] = '\0';

  Serial.println(rawSerialData);

  JsonDocument doc;

  DeserializationError error = deserializeJson(doc, rawSerialData);

  if (error) {
    Serial.print("deserializeJson() failed: ");
    Serial.println(error.c_str());
    return;
  }

  timecount = 0;
  const char* type = doc["t"] | "";
// If the type is p_def then extract the pilot info and store in the pilots array for later use when the time info is received
  if (strcmp(type, "p_def") == 0) {

      JsonObject d = doc["d"];

      int id = d["id"] | 0;
      const char* name = d["name"] | "";

      pilots[pilotCount].id = id;

      strncpy(pilots[pilotCount].name, name,
              sizeof(pilots[pilotCount].name) - 1);

      pilots[pilotCount].name[
        sizeof(pilots[pilotCount].name) - 1
      ] = '\0';

      pilotCount++;
      /*
      Serial.print("Stored Pilot ");
      Serial.print(id);
      Serial.print(" = ");
      Serial.println(name);
      */
    }
// if the type is p_list then extract the pilot list and display the pilot names on the serial monitor
  if (strcmp(type, "p_list") == 0) {

      JsonArray pilotList = doc["d"].as<JsonArray>();

      Serial.println("Pilot List:");

      int pilotlisty = 0;
      canvas_time.fillScreen(0x0000); // Clear canvas (not display)
      for (JsonVariant v : pilotList) {

        int id = v.as<int>();

        Serial.print(id);
        Serial.print(" -> ");

        Serial.println(getPilotName(id));

        canvas_time.setFont();
        canvas_time.setTextSize(1);
        canvas_time.setTextColor(dma_display->color444(15,15,15));
        canvas_time.setCursor(2, pilotlisty); // Pos. is BASE LINE when using fonts!
        canvas_time.print(getPilotName(id));
       // dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
        pilotlisty += 8;
      }
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
    canvas_time_type.setTextColor(dma_display->color444(0,15,15));
    canvas_time_type.print("Pilots");
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
    delay(25000);
    }  
// If the type is time then extract the time and other info and display on the matrix
  if (strcmp(type, "time") == 0) {

    JsonObject d = doc["d"].as<JsonObject>();

    int slot_time = d["slot_time"] | 0;
    bool no_fly   = d["no_fly"] | false;

    strcpy(timepart, d["time_s"] | "");
    snprintf(r_num, sizeof(r_num), "%d", d["r_num"] | 0);
    strcpy(g_let,  d["g_let"]  | "");
    snprintf(f_num, sizeof(f_num), "%d", d["f_num"] | 0);
    strcpy(sect,   d["sect"]   | "");
    strcpy(task_name, d["task_name"] | "");
  // Drop the first 13 char from the task name
    memmove(task_name, task_name + 13, strlen(task_name + 13) + 1);
  // change the time received from 00:00 to 0000
    time_s[0] = timepart[0];
    time_s[1] = timepart[1];
    time_s[2] = timepart[3];
    time_s[3] = timepart[4];
    time_s[4] = '\0';

    /*
    Serial.print("Type = ");
    Serial.println(type);

    Serial.print("slot_time = ");
    Serial.println(slot_time);

    Serial.print("no_fly = ");
    Serial.println(no_fly);

    Serial.print("time_s = ");
    Serial.println(time_s);

    Serial.print("r_num = ");
    Serial.println(r_num);

    Serial.print("g_let = ");
    Serial.println(g_let);

    Serial.print("f_num = ");
    Serial.println(f_num);

    Serial.print("sect = ");
    Serial.println(sect);

    Serial.print("task_name = ");
    Serial.println(task_name);
    */
   //###########If the Task is N/A     #############
  if(strcmp(task_name, "Superfly") == 0){
    canvas_group_task.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    //canvas_group_task.setFont();
    //canvas_group_task.setTextSize(1);
    //canvas_group_task.setCursor(0, 1);    // start at top left, with 8 pixel of spacing
    //canvas_group_task.setTextColor(dma_display->color444(15,15,15));
    //canvas_group_task.print("Round-");
    //canvas_group_task.print(r_num);
    //canvas_group_task.print(" Group-");
    //canvas_group_task.print(g_let);
    //canvas_group_task.setCursor(0, 9);    // start at top left, with 8 pixel of spacing
    //canvas_group_task.setTextColor(dma_display->color444(15,15,15));
    //canvas_group_task.print(task_name);
    dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
   
 }
  //############################# If the flight number is 0 then only display Round and Group######################
  else if(strcmp(f_num, "1") == 0){
     canvas_group_task.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
     canvas_group_task.setFont();
     canvas_group_task.setTextSize(1);
     canvas_group_task.setCursor(0, 1);    // start at top left, with 8 pixel of spacing
     canvas_group_task.setTextColor(dma_display->color444(15,15,15));
     canvas_group_task.print("Round-");
     canvas_group_task.print(r_num);
     canvas_group_task.print(" Group-");
     canvas_group_task.print(g_let);
     canvas_group_task.setCursor(0, 9);    // start at top left, with 8 pixel of spacing
     canvas_group_task.setTextColor(dma_display->color444(15,15,15));
     canvas_group_task.print(task_name);
     dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
    
  }
  else {
     //#############################Else If the flight number is > 0 then display Round and Group and Flight number######################
     if (time_s[3] == '4') {
      canvas_group_task.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
      canvas_group_task.setFont();
      canvas_group_task.setTextSize(1);
      canvas_group_task.setCursor(0, 1);    // start at top left, with 8 pixel of spacing
      canvas_group_task.setTextColor(dma_display->color444(15,15,15));
      canvas_group_task.print("RO-");
      canvas_group_task.print(r_num);
      canvas_group_task.print(" GR-");
      canvas_group_task.print(g_let);
      canvas_group_task.print(" FL-");
      canvas_group_task.print(f_num);
      canvas_group_task.setCursor(0, 9);    // start at top left, with 8 pixel of spacing
      canvas_group_task.setTextColor(dma_display->color444(15,15,15));
      canvas_group_task.print(task_name);
      dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());

    }
      else if (time_s[3] == '9') {
        canvas_group_task.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
        canvas_group_task.setFont(&FreeSansBold9pt7b);
        canvas_group_task.setTextSize(1);
        canvas_group_task.setCursor(10, 13);    // start at top left, with 8 pixel of spacing
        canvas_group_task.setTextColor(dma_display->color444(15,15,15));
        canvas_group_task.print("Flight ");
        canvas_group_task.print(f_num);
        dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
    }
      else {
        canvas_group_task.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
        dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
    }
  }
  
  //###########If the Task is Superfly     #############
  if(strcmp(sect, "Superfly") == 0){
    //Time Type canvas
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
    canvas_time_type.setTextColor(dma_display->color444(0,0,15));
    canvas_time_type.print(time_s[0]);
    canvas_time_type.print(time_s[1]);
    canvas_time_type.print(':');
    canvas_time_type.print(time_s[2]);
    canvas_time_type.print(time_s[3]);
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    //Time canvas
    canvas_time.setFont(&FreeSansBold18pt7b);
    canvas_time.setTextSize(1);
    canvas_time.setTextColor(dma_display->color444(15,15,0));
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    //canvas_time.fillCircle(80 , 31, 2, (dma_display->color444(0,0,15)));
    //canvas_time.fillCircle(80 , 14, 2, (dma_display->color444(0,0,15)));
    canvas_time.setCursor(8, 30); // Pos. is BASE LINE when using fonts!
    canvas_time.print("Superfly");
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }

  //###########If the Time type is Land #############
  else if(strcmp(sect, "Landing Window") == 0){
    //Time Type canvas
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
    canvas_time_type.setTextColor(dma_display->color444(15,15,0));
    canvas_time_type.print("Land");
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    //Time canvas
    canvas_time.setFont(&FreeMonoBold18pt7b);
    canvas_time.setTextSize(2);
    canvas_time.setTextColor(dma_display->color444(15,15,0));
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.fillCircle(80 , 31, 2, (dma_display->color444(15,15,0)));
    canvas_time.fillCircle(80 , 14, 2, (dma_display->color444(15,15,0)));
    canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
    canvas_time.print(time_s);
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }

  //###########If the Time type is Work #############
  else if(strcmp(sect, "Working Time") == 0){
    //Time Type canvas
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
    canvas_time_type.setTextColor(dma_display->color444(0,15,0));
    canvas_time_type.print("Work ");
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    //Time canvas
    canvas_time.setFont(&FreeMonoBold18pt7b);
    canvas_time.setTextSize(2);
    canvas_time.setTextColor(dma_display->color444(0,15,0));
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.fillCircle(80 , 31, 2, (dma_display->color444(0,15,0)));
    canvas_time.fillCircle(80 , 14, 2, (dma_display->color444(0,15,0)));
    canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
    canvas_time.print(time_s);
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }
 
  //###########If the Time type is No Fly #############
  else if(strcmp(sect, "No Fly Time") == 0){
    //Time Type canvas
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
    canvas_time_type.setTextColor(dma_display->color444(15,0,0));
    canvas_time_type.print("NoFly");
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    //Time canvas
    canvas_time.setFont(&FreeMonoBold18pt7b);
    canvas_time.setTextSize(2);
    canvas_time.setTextColor(dma_display->color444(15,0,0));
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.fillCircle(80 , 31, 2, (dma_display->color444(15,0,0)));
    canvas_time.fillCircle(80 , 14, 2, (dma_display->color444(15,0,0)));
    canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
    canvas_time.print(time_s);
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }

   //###########If the Time type is Prep  ############# Waiting for next group
   else if(strcmp(sect, "Preparation Time") == 0){
    //Time Type canvas
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
    canvas_time_type.setTextColor(dma_display->color444(0,15,15));
    canvas_time_type.print("Prep");
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    //Time canvas
    canvas_time.setFont(&FreeMonoBold18pt7b);
    canvas_time.setTextSize(2);
    canvas_time.setTextColor(dma_display->color444(0,15,15));//
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.fillCircle(80 , 31, 2, (dma_display->color444(0,15,15)));
    canvas_time.fillCircle(80 , 14, 2, (dma_display->color444(0,15,15)));
    canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
    canvas_time.print(time_s);
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }

  //###########If the Time type is Spare  #############
  else if(strcmp(sect, "Waiting for next group") == 0){

    if(strcmp(time_s, "0000") == 0){
      //Time Type canvas
      canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
      dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

      //Time canvas
      canvas_time.setFont(&FreeMonoBold18pt7b);
      canvas_time.setTextSize(2);
      canvas_time.setTextColor(dma_display->color444(15,0,0));
      canvas_time.fillScreen(0x0000); // Clear canvas (not display)
      canvas_time.fillCircle(80 , 31, 2, (dma_display->color444(15,0,0)));
      canvas_time.fillCircle(80 , 14, 2, (dma_display->color444(15,0,0)));
      canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
      canvas_time.print("0000");
      //canvas_time.print(time_s);
      dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

    }
    else {
      //Time Type canvas
      canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
      canvas_time_type.setFont(&FreeSansBold9pt7b);
      canvas_time_type.setTextSize(1);
      canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
      canvas_time_type.setTextColor(dma_display->color444(15,15,15));
      canvas_time_type.print("Wait ");
      dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

      //Time canvas
      canvas_time.setFont(&FreeMonoBold18pt7b);
      canvas_time.setTextSize(2);
      canvas_time.setTextColor(dma_display->color444(15,0,15));
      canvas_time.fillScreen(0x0000); // Clear canvas (not display)
      canvas_time.fillCircle(80 , 31, 2, (dma_display->color444(15,0,15)));
      canvas_time.fillCircle(80 , 14, 2, (dma_display->color444(15,0,15)));
      canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
      canvas_time.print(time_s);
      dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
    }
  }

  //###########If the Time type is Announcement  #############
  else if(strcmp(sect, "Announcement in progress") == 0){
    //Time Type canvas
    //Time Type canvas
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
    canvas_time_type.setTextColor(dma_display->color444(15,15,15));
    canvas_time_type.print("Speak");
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());
    //canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    //dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    canvas_time.setFont(&FreeSansBold18pt7b);
    canvas_time.setTextSize(1);
    canvas_time.setTextColor(dma_display->color444(15,15,15));
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.setCursor(8, 30); // Pos. is BASE LINE when using fonts!
    canvas_time.print("Superfly");
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }


  //###########If the Time type is Test   #############
  else if(strcmp(sect, "Test Flying Time") == 0){
    //Time Type canvas
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
    canvas_time_type.setTextColor(dma_display->color444(15,15,7));
    canvas_time_type.print("Test");
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    
    //Time canvas
    canvas_time.setFont(&FreeMonoBold18pt7b);
    canvas_time.setTextSize(2);
    canvas_time.setTextColor(dma_display->color444(15,15,7));
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.fillCircle(80 , 31, 2, (dma_display->color444(15,15,7)));
    canvas_time.fillCircle(80 , 14, 2, (dma_display->color444(15,15,7)));
    canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
    canvas_time.print(time_s);
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }

  //###########If the Time type is ToD     #############
  else if(strcmp(sect, "Actual Time HH:MM") == 0){
    //Time Type canvas
    //canvas_group_task.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    //canvas_group_task.fillScreen(0x0000); // Clear canvas (not display)
    //dma_display->drawRGBBitmap(0, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
    canvas_time_type.setTextColor(dma_display->color444(15,15,15));
    canvas_time_type.print(timepart);
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    //Time canvas
    /*
    canvas_time.setFont(&FreeMonoBold18pt7b);
    canvas_time.setTextSize(2);
    canvas_time.setTextColor(dma_display->color444(15,15,15));
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.fillCircle(80 , 31, 2, (dma_display->color444(15,15,15)));
    canvas_time.fillCircle(80 , 14, 2, (dma_display->color444(15,15,15)));
    canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
    canvas_time.print(time_s);
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
    */
    canvas_time.setFont(&FreeSansBold18pt7b);
    canvas_time.setTextSize(1);
    canvas_time.setTextColor(dma_display->color444(15,15,15));
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.setCursor(8, 30); // Pos. is BASE LINE when using fonts!
    canvas_time.print("Superfly");
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }
  

    digitalWrite(LED_BUILTIN, LOW); //switch LED off
}
}

void setup() {


  Serial.begin(19200);
  // Module configuration
  HUB75_I2S_CFG mxconfig(
  PANEL_RES_X,   // module width
  PANEL_RES_Y,   // module height
  PANEL_CHAIN,   // Chain length
  _pins          // Pin mapping
);
  //mxconfig.gpio.e = 18;
  mxconfig.clkphase = false;
  mxconfig.driver = HUB75_I2S_CFG::FM6126A;
 mxconfig.i2sspeed = HUB75_I2S_CFG::HZ_20M;

  // Display Setup
  matrix = new MatrixPanel_I2S_DMA(mxconfig);
  
  
  matrix->begin();
  matrix->setBrightness8(255); //0-255
  //matrix->setBrightness8(255); //0-255
  matrix->clearScreen();
  
  // create VirtualDisplay object based on our newly created dma_display object
  dma_display = new VirtualMatrixPanel((*matrix), NUM_ROWS, NUM_COLS, PANEL_RES_X, PANEL_RES_Y, VIRTUAL_MATRIX_CHAIN_TYPE);

  // Display Super fly on startup
  canvas_time.setFont(&FreeSansBold18pt7b);
  canvas_time.setTextSize(1);
  canvas_time.setTextColor(dma_display->color444(15,15,15));
  canvas_time.fillScreen(0x0000); // Clear canvas (not display)
  canvas_time.setCursor(8, 30); // Pos. is BASE LINE when using fonts!
  canvas_time.print("Superfly");
  dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  // Set device as a Wi-Fi Station
  WiFi.mode(WIFI_STA);

  // Init ESP-NOW
  //If the initialization was successful 
  if (esp_now_init() == ESP_OK) {
    Serial.println("ESPNow Init Success");
  }
  //If there was an initialistaion error 
  else {
    Serial.println("ESPNow Init Failed");
  //  ESP.restart();
  }

  
  // Once ESPNow is successfully Init, we will register for recv CB to
  // get recv packer info
  //esp_now_set_self_role(ESP_NOW_ROLE_SLAVE);
  esp_now_register_recv_cb(esp_now_recv_cb_t(OnDataRecv));
}




void loop() {
 /* 
  delay(100);
  timecount++;

  if(timecount > 25){
    canvas_group_task.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
    
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    canvas_time.setFont(&FreeSansBold18pt7b);
    canvas_time.setTextSize(1);
    canvas_time.setTextColor(dma_display->color444(15,15,15));
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.setCursor(8, 30); // Pos. is BASE LINE when using fonts!
    canvas_time.print("Superfly");
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
 }
  */
}
