#pragma once

// Receives ESP-NOW broadcasts. The receive callback only copies each packet into a
// queue; the main loop takes packets off it and does the parsing and drawing.

#define PACKET_MAX 250 // Longest JSON payload accepted (v2 packets reach 235 bytes)

// Puts the radio on ESPNOW_CHANNEL, initialises ESP-NOW and registers the callback
void espnowRxBegin();

// Oldest queued packet (NUL-terminated JSON), or nullptr if the queue is empty.
// Valid until espnowRxPop() is called.
const char *espnowRxPeek();

// Discards the packet returned by espnowRxPeek()
void espnowRxPop();
