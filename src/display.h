#pragma once

#include <Arduino.h>

// What is shown for one "time" update, as used for drawing.
// Must be zero-initialised (memset) so two instances can be compared with memcmp.
struct TimeInfo
{
  char timeOfDay[7]; // "HH:MM", time-of-day section only
  char timeStr[5];   // "MMSS" countdown digits, no colon
  char round[4];
  char group[4];
  char flight[4];
  char sc[3];        // Section code: "PT", "WT", "TD", ...
  char task[50];
};

// Initialises the panel chain and shows the "Superfly" splash
void displayBegin();

// Draws round/group/flight, task name, section label and countdown
void drawTime(const TimeInfo &t);

// Draws the "Pilots" label and one name per line
void drawRoster(const char *const names[], int count);
