#include "config.h"
#include <Arduino.h>
#include <esp_now.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include "espnow_rx.h"

#define QUEUE_SIZE 16

struct Packet
{
  uint32_t rxMs;             // millis() when the callback ran
  char data[PACKET_MAX + 1]; // NUL-terminated
};

static Packet packetQueue[QUEUE_SIZE];
static volatile uint8_t queueHead = 0; // Written only by the callback
static volatile uint8_t queueTail = 0; // Written only by the main loop

// ESP-NOW receive callback (Wi-Fi task): copies the packet into the queue and returns
static void onDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len)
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

  packetQueue[queueHead].rxMs = millis();
  memcpy(packetQueue[queueHead].data, incomingData, len);
  packetQueue[queueHead].data[len] = '\0';
  __sync_synchronize(); // Make the data visible before publishing the slot
  queueHead = next;
}

void espnowRxBegin()
{
  // Set device as a Wi-Fi Station
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();

  // Force the ESP-NOW channel (must match the transmitter)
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

  if (esp_now_init() == ESP_OK)
  {
    Serial.println("ESPNow Init Success");
  }
  else
  {
    Serial.println("ESPNow Init Failed");
  }

  // Registered even if init failed
  esp_now_register_recv_cb(onDataRecv);
}

const char *espnowRxPeek(uint32_t &rxMs)
{
  if (queueTail == queueHead)
  {
    return nullptr;
  }
  rxMs = packetQueue[queueTail].rxMs;
  return packetQueue[queueTail].data;
}

void espnowRxPop()
{
  queueTail = (queueTail + 1) % QUEUE_SIZE;
}
