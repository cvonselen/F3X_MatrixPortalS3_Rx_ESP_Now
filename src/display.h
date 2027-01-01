#pragma once

#include <Arduino.h>

// Fields of a "time" packet, as used for drawing
struct TimeInfo
{
  char timeOfDay[7]; // "HH:MM" or "MM:SS" exactly as sent
  char timeStr[5];   // "MMSS": timeOfDay without the colon
  char round[4];
  char group[4];
  char flight[4];
  char sect[30];
  char task[50];
};

// Initialises the panel chain and shows the "Superfly" splash
void displayBegin();

// Draws round/group/flight, task name, section label and countdown
void drawTime(const TimeInfo &t);

// Draws the "Pilots" label and one name per line
void drawRoster(const char *const names[], int count);
