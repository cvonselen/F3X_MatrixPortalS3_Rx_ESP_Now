#include <Arduino.h>
#include "display.h"
#include "espnow_rx.h"
#include "protocol_v2.h"

void setup()
{
  Serial.begin(19200);

  displayBegin();
  espnowRxBegin();
}

void loop()
{
  uint32_t rxMs;
  const char *packet = espnowRxPeek(rxMs);
  if (packet != nullptr)
  {
    protocolProcess(packet, rxMs);
    espnowRxPop();
  }

  protocolTick();
}
