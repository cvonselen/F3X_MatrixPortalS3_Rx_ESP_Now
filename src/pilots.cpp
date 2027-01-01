#include <Arduino.h>
#include "pilots.h"

struct Pilot
{
  int id;
  char name[40];
};

static Pilot pilots[50];
static int pilotCount = 0;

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
    if (pilotCount >= (int)(sizeof(pilots) / sizeof(pilots[0])))
    {
      return;
    }
    p = &pilots[pilotCount++];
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
