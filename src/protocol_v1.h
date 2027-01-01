#pragma once

#include <stdint.h>

// Interprets the JSON envelope {"t": type, "d": data} and updates the pilot store
// and the display. Implements protocol v1 (p_def, p_list, time).

// Handles one NUL-terminated JSON packet received at rxMs (millis())
void protocolProcess(const char *json, uint32_t rxMs);
