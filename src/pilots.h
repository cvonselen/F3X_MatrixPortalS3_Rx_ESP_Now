#pragma once

// Adds a pilot, or updates the name if the id is already stored. Ignored when full.
void upsertPilot(int id, const char *name);

// Returns "Unknown" for ids that have not been stored
const char *getPilotName(int id);
