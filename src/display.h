#pragma once

#include <Arduino.h>

// Big countdown: each digit that is about to change rolls out downwards while the next one rolls
// in from above. It starts CLOCK_ROLL_MS before the second changes and ends exactly when the
// new digit is due, in CLOCK_ROLL_STEPS frames.
static const int CLOCK_ROLL_MS = 250;
static const int CLOCK_ROLL_STEPS = 10;

// What is shown for one "time" update, as used for drawing.
// Must be zero-initialised (memset) so two instances can be compared with memcmp.
struct TimeInfo
{
  char timeOfDay[7]; // "HH:MM", time-of-day section only
  char timeStr[5];   // "MMSS" countdown digits, no colon
  char nextTimeStr[5]; // "MMSS" one second on, only valid while rollStep > 0
  uint8_t rollStep;    // 0 = no roll; 1..CLOCK_ROLL_STEPS = how far the digits have rolled
  char round[4];
  char group[4];
  char flight[4];
  char sc[3]; // Section code: "PT", "WT", "TD", ...
  char task[50];
  bool hideClock; // Paused: true during the "off" half of the flash, so the big clock is blank
};

// Initialises the panel chain and shows the "Superfly" splash
void displayBegin();

// Draws round/group/flight, task name, section label and countdown
void drawTime(const TimeInfo &t);

// Sets the link-health pixel in the top right corner: 0 = red (no packets), 100 = green (all
// expected packets received). It is kept when regions are redrawn.
void drawStatusPixel(int percent);

// Advances the vertical scroll between section types; does nothing when none is running
void sectionScrollTick();

// Advances the alternation of the round/group and task-name lines; does nothing when they are
// not being shown
void groupTaskTick();

// Advances the scrolling task name of the Announcement section; does nothing in other sections
void announceTick();

// Advances the vertical scroll between the Prep label and the small countdown; does nothing
// when no transition is running
void prepLabelTick();

// Starts the pilot roster: stores the names (copied), lays them out three per column and
// starts scrolling right to left. If label is not null it is drawn in the section-label
// area. Call rosterTick() to animate it.
void rosterBegin(const char *const names[], int count, const char *label);

// Advances the roster scroll and redraws when it moves. Returns false if no roster has been
// received or, when endless is false, once it has scrolled its set number of passes.
// With endless true it keeps scrolling and returns true.
bool rosterTick(bool endless);
