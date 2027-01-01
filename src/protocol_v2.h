#pragma once

#include <stdint.h>

// Interprets the JSON envelope {"t": type, "d": data} and updates the pilot store
// and the display. Implements protocol v2 (time, p_defs, p_list); see
// ESPNOW_V2_PROTOCOL.md.

// Handles one NUL-terminated JSON packet received at rxMs (millis())
void protocolProcess(const char *json, uint32_t rxMs);

// Self-clocks the countdown from the last "time" packet and redraws when what is
// shown changes. Call often from loop(), with or without a packet.
void protocolTick();
