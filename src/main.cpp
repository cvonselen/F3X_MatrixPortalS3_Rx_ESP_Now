#include <Arduino.h>
#include "display.h"
#include "espnow_rx.h"
#include "protocol_v1.h"

void setup()
{
  Serial.begin(19200);

  displayBegin();
  espnowRxBegin();
}

void loop()
{
  const char *packet = espnowRxPeek();
  if (packet == nullptr)
  {
    return;
  }

  protocolProcess(packet);
  espnowRxPop();
}
