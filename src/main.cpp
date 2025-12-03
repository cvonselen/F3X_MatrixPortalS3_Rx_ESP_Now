#include <Arduino.h>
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

char rawSerialData[150] = "";
char timepart[7] = "";
char timeTypeIn[3] = "";
char timeType[17] = "";
char groupChr[3] = "";
char roundChr[3] = "";
char flightChr[3] = "";
char taskChr[25] = "";
int timecount = 0;
//char strbright[4] = "255";
//int bright = 200;

//MatrixPanel_I2S_DMA dma_display;
MatrixPanel_I2S_DMA *matrix = nullptr;

// placeholder for the virtual display object
VirtualMatrixPanel  *dma_display = nullptr;

//Setup display canvases
GFXcanvas16 canvas_time(160, 46); // Time Block Canvas
GFXcanvas16 canvas_time_type(56, 17); // Time Time Type W T P X 
GFXcanvas16 canvas_group_task(104, 17); // Time Time Type W T P X


// Callback function that will be executed when data is received
void OnDataRecv(uint8_t * mac, uint8_t *incomingData, uint8_t len) {
  memcpy(rawSerialData, incomingData, sizeof(rawSerialData));
  //Serial.print("Bytes received: ");
  Serial.println(rawSerialData);
  
  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, rawSerialData);

  // Test if parsing succeeds.
    if (error) {
    Serial.print(F("deserializeJson() failed: "));
    Serial.println(error.f_str());
    return;
  }

  timecount = 0;
  strcpy(timepart, doc["time"]); //timepart = doc["time"];
  strcpy(timeType, doc["timetype"]);  //timeType = doc["timetype"]; 
  strcpy(groupChr, doc["group"]); //groupChr = doc["group"];
  strcpy(roundChr, doc["round"]); //roundChr = doc["round"];
  strcpy(flightChr, doc["flight"]); //flightChr = doc["flight"];
  strcpy(taskChr, doc["task"]); //taskChr = doc["task"];
  int bright = doc["bright"];
  matrix->setBrightness8(bright); //0-255
  //bright = atoi(strbright);
  /*    
  Serial.print("Time = ");
  Serial.print(timepart);
  Serial.print(" TimeType = ");
  Serial.print(timeType);
  Serial.print(" Group = ");
  Serial.print(groupChr);
  Serial.print(" Round = ");
  Serial.print(roundChr);
  Serial.print(" Flight = ");
  Serial.print(flightChr);
  Serial.print(" Task = ");
  Serial.print(taskChr);
  Serial.print(" bright = ");
  Serial.print(bright);
  Serial.print("\n");
  */
   //###########If the Task is N/A     #############
  if(strcmp(taskChr, "Superfly") == 0){
    canvas_group_task.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    //canvas_group_task.setFont();
    //canvas_group_task.setTextSize(1);
    //canvas_group_task.setCursor(0, 1);    // start at top left, with 8 pixel of spacing
    //canvas_group_task.setTextColor(dma_display->color444(15,15,15));
    //canvas_group_task.print("Round-");
    //canvas_group_task.print(roundChr);
    //canvas_group_task.print(" Group-");
    //canvas_group_task.print(groupChr);
    //canvas_group_task.setCursor(0, 9);    // start at top left, with 8 pixel of spacing
    //canvas_group_task.setTextColor(dma_display->color444(15,15,15));
    //canvas_group_task.print(taskChr);
    dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
   
 }
  //############################# If the flight number is 0 then only display Round and Group######################
  else if(strcmp(flightChr, "0") == 0){
     canvas_group_task.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
     canvas_group_task.setFont();
     canvas_group_task.setTextSize(1);
     canvas_group_task.setCursor(0, 1);    // start at top left, with 8 pixel of spacing
     canvas_group_task.setTextColor(dma_display->color444(15,15,15));
     canvas_group_task.print("Round-");
     canvas_group_task.print(roundChr);
     canvas_group_task.print(" Group-");
     canvas_group_task.print(groupChr);
     canvas_group_task.setCursor(0, 9);    // start at top left, with 8 pixel of spacing
     canvas_group_task.setTextColor(dma_display->color444(15,15,15));
     canvas_group_task.print(taskChr);
     dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
    
  }
  else {
     //#############################Else If the flight number is > 0 then display Round and Group and Flight number######################
     if (timepart[3] == '4') {
      canvas_group_task.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
      canvas_group_task.setFont();
      canvas_group_task.setTextSize(1);
      canvas_group_task.setCursor(0, 1);    // start at top left, with 8 pixel of spacing
      canvas_group_task.setTextColor(dma_display->color444(15,15,15));
      canvas_group_task.print("RO-");
      canvas_group_task.print(roundChr);
      canvas_group_task.print(" GR-");
      canvas_group_task.print(groupChr);
      canvas_group_task.print(" FL-");
      canvas_group_task.print(flightChr);
      canvas_group_task.setCursor(0, 9);    // start at top left, with 8 pixel of spacing
      canvas_group_task.setTextColor(dma_display->color444(15,15,15));
      canvas_group_task.print(taskChr);
      dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());

    }
      else if (timepart[3] == '9') {
        canvas_group_task.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
        canvas_group_task.setFont(&FreeSansBold9pt7b);
        canvas_group_task.setTextSize(1);
        canvas_group_task.setCursor(10, 13);    // start at top left, with 8 pixel of spacing
        canvas_group_task.setTextColor(dma_display->color444(15,15,15));
        canvas_group_task.print("Flight ");
        canvas_group_task.print(flightChr);
        dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
    }
  }
  
  //###########If the Task is Superfly     #############
  if(strcmp(taskChr, "Superfly") == 0){
    //Time Type canvas
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
    canvas_time_type.setTextColor(dma_display->color444(0,0,15));
    canvas_time_type.print(timepart[0]);
    canvas_time_type.print(timepart[1]);
    canvas_time_type.print(':');
    canvas_time_type.print(timepart[2]);
    canvas_time_type.print(timepart[3]);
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
  else if(strcmp(timeType, "Land ") == 0){
    //Time Type canvas
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
    canvas_time_type.setTextColor(dma_display->color444(15,7,00));
    canvas_time_type.print("Land");
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    //Time canvas
    canvas_time.setFont(&FreeMonoBold18pt7b);
    canvas_time.setTextSize(2);
    canvas_time.setTextColor(dma_display->color444(15,7,0));
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.fillCircle(80 , 31, 2, (dma_display->color444(15,7,0)));
    canvas_time.fillCircle(80 , 14, 2, (dma_display->color444(15,7,0)));
    canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
    canvas_time.print(timepart);
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }

  //###########If the Time type is Work #############
  else if(strcmp(timeType, "Work ") == 0){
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
    canvas_time.print(timepart);
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }
 
  //###########If the Time type is No Fly #############
  else if(strcmp(timeType, "NoFly") == 0){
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
    canvas_time.print(timepart);
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }

   //###########If the Time type is Prep  #############
   else if(strcmp(timeType, "Prep ") == 0){
    //Time Type canvas
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
    canvas_time_type.setTextColor(dma_display->color444(15,15,0));
    canvas_time_type.print("Prep");
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    //Time canvas
    canvas_time.setFont(&FreeMonoBold18pt7b);
    canvas_time.setTextSize(2);
    canvas_time.setTextColor(dma_display->color444(0,0,15));//
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.fillCircle(80 , 31, 2, (dma_display->color444(0,0,15)));
    canvas_time.fillCircle(80 , 14, 2, (dma_display->color444(0,0,15)));
    canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
    canvas_time.print(timepart);
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }

  //###########If the Time type is Spare  #############
  else if(strcmp(timeType, "Spare") == 0){

    if(strcmp(timepart, "0000") == 0){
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
      //canvas_time.print(timepart);
      dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

    }
    else {
      //Time Type canvas
      canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
      canvas_time_type.setFont(&FreeSansBold9pt7b);
      canvas_time_type.setTextSize(1);
      canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
      canvas_time_type.setTextColor(dma_display->color444(7,0,7));
      canvas_time_type.print("Spare");
      dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

      //Time canvas
      canvas_time.setFont(&FreeMonoBold18pt7b);
      canvas_time.setTextSize(2);
      canvas_time.setTextColor(dma_display->color444(7,0,7));
      canvas_time.fillScreen(0x0000); // Clear canvas (not display)
      canvas_time.fillCircle(80 , 31, 2, (dma_display->color444(7,0,7)));
      canvas_time.fillCircle(80 , 14, 2, (dma_display->color444(7,0,7)));
      canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
      canvas_time.print(timepart);
      dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
    }
  }

  //###########If the Time type is Super  #############
  else if(strcmp(timeType, "Super") == 0){
    //Time Type canvas
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    canvas_time.setFont(&FreeSansBold18pt7b);
    canvas_time.setTextSize(1);
    canvas_time.setTextColor(dma_display->color444(15,15,0));
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.setCursor(8, 30); // Pos. is BASE LINE when using fonts!
    canvas_time.print("Superfly");
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }


  //###########If the Time type is Test   #############
  else if(strcmp(timeType, "Test ") == 0){
    //Time Type canvas
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
    canvas_time_type.setTextColor(dma_display->color444(0,15,15));
    canvas_time_type.print("Test");
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    
    //Time canvas
    canvas_time.setFont(&FreeMonoBold18pt7b);
    canvas_time.setTextSize(2);
    canvas_time.setTextColor(dma_display->color444(0,15,15));
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.fillCircle(80 , 31, 2, (dma_display->color444(0,15,15)));
    canvas_time.fillCircle(80 , 14, 2, (dma_display->color444(0,15,15)));
    canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
    canvas_time.print(timepart);
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }

  //###########If the Time type is ToD     #############
  else if(strcmp(timeType, "ToD  ") == 0){
    //Time Type canvas
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    canvas_time_type.setFont(&FreeSansBold9pt7b);
    canvas_time_type.setTextSize(1);
    canvas_time_type.setCursor(1, 14);    // start at top left, with 8 pixel of spacing
    canvas_time_type.setTextColor(dma_display->color444(0,0,15));
    canvas_time_type.print("ToD");
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    //Time canvas
    canvas_time.setFont(&FreeMonoBold18pt7b);
    canvas_time.setTextSize(2);
    canvas_time.setTextColor(dma_display->color444(0,0,15));
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.fillCircle(80 , 31, 2, (dma_display->color444(0,0,15)));
    canvas_time.fillCircle(80 , 14, 2, (dma_display->color444(0,0,15)));
    canvas_time.setCursor(-5, 44); // Pos. is BASE LINE when using fonts!
    canvas_time.print(timepart);
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());

  }
  

    digitalWrite(LED_BUILTIN, LOW); //switch LED off
}


void setup() {

  // Module configuration
  HUB75_I2S_CFG mxconfig(
  PANEL_RES_X,   // module width
  PANEL_RES_Y,   // module height
  PANEL_CHAIN,   // Chain length
  _pins          // Pin mapping
);
  //mxconfig.gpio.e = 18;
  mxconfig.clkphase = false;
  //mxconfig.driver = HUB75_I2S_CFG::FM6126A;

  // Display Setup
  matrix = new MatrixPanel_I2S_DMA(mxconfig);
  
  
  matrix->begin();
  matrix->setBrightness8(200); //0-255
  matrix->clearScreen();
  
  // create VirtualDisplay object based on our newly created dma_display object
  dma_display = new VirtualMatrixPanel((*matrix), NUM_ROWS, NUM_COLS, PANEL_RES_X, PANEL_RES_Y, VIRTUAL_MATRIX_CHAIN_TYPE);

  // Display Super fly on startup
  canvas_time.setFont(&FreeSansBold18pt7b);
  canvas_time.setTextSize(1);
  canvas_time.setTextColor(dma_display->color444(15,15,0));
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
  
  delay(100);
  timecount++;

  if(timecount > 25){
    canvas_group_task.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    dma_display->drawRGBBitmap(56, 0, canvas_group_task.getBuffer(), canvas_group_task.width(), canvas_group_task.height());
    
    canvas_time_type.fillScreen(dma_display->color444(0,0,0)); // Clear canvas (not display)
    dma_display->drawRGBBitmap(0, 0, canvas_time_type.getBuffer(), canvas_time_type.width(), canvas_time_type.height());

    canvas_time.setFont(&FreeSansBold18pt7b);
    canvas_time.setTextSize(1);
    canvas_time.setTextColor(dma_display->color444(15,15,0));
    canvas_time.fillScreen(0x0000); // Clear canvas (not display)
    canvas_time.setCursor(8, 30); // Pos. is BASE LINE when using fonts!
    canvas_time.print("Superfly");
    dma_display->drawRGBBitmap(0, 18, canvas_time.getBuffer(), canvas_time.width(), canvas_time.height());
 }
  
}