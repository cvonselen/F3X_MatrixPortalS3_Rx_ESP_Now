#include <Arduino.h>
#include "pilots.h"

struct Pilot
{
  int id;
  char name[40];
};

static Pilot pilots[50];
static int pilotCount = 0;
static int pilotNext = 0; // Slot to recycle next once the store is full (oldest first)

void upsertPilot(int id, const char *name)
{
  Pilot *p = nullptr;
  for (int i = 0; i < pilotCount; i++)
  {
    if (pilots[i].id == id)
    {
      p = &pilots[i];
      break;
    }
  }

  if (p == nullptr)
  {
    const int capacity = (int)(sizeof(pilots) / sizeof(pilots[0]));
    if (pilotCount < capacity)
    {
      p = &pilots[pilotCount++];
    }
    else
    {
      // Full: recycle the oldest entry so new pilots (a new event) are not lost forever
      p = &pilots[pilotNext];
      pilotNext = (pilotNext + 1) % capacity;
    }
    p->id = id;
  }

  strncpy(p->name, name, sizeof(p->name) - 1);
  p->name[sizeof(p->name) - 1] = '\0';
}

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
