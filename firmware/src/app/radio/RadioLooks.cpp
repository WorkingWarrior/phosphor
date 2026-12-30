#ifdef BOARD_TOUCH349

#include "RadioLooks.h"
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>
#include "../../core/Prefs.h"
#include "../../core/Str.h"
#include "Radio.h"

namespace radio_looks {

static const char *const SLOT_KEYS[SLOT_COUNT] = { "dancers", "cassette", "none" };
static const char *const EQ_KEYS[EQ_COUNT] = { "bars", "peaks", "mirror", "vu", "scope" };

static Prefs prefs;
static int slot_ = -1, eq_ = -1;  // -1 = not read yet

static void load()
{
  if (slot_ >= 0) return;
  prefs.begin("radio", true);
  slot_ = prefs.getUChar("slot", DANCERS) % SLOT_COUNT;
  eq_ = prefs.getUChar("eq", BARS) % EQ_COUNT;
  prefs.end();
}

static void save()
{
  prefs.begin("radio", false);
  prefs.putUChar("slot", slot_);
  prefs.putUChar("eq", eq_);
  prefs.end();
}

int slot()
{
  load();
  return slot_;
}

int eq()
{
  load();
  return eq_;
}

void nextSlot()
{
  load();
  slot_ = slot_ == NO_SLOT ? DANCERS : (slot_ + 1) % SLOT_COUNT;
  save();
}

void nextEq()
{
  load();
  eq_ = (eq_ + 1) % EQ_COUNT;
  save();
}

void command(const std::string &arg)
{
  load();
  if (arg == "eq") eq_ = (eq_ + 1) % EQ_COUNT;
  else if (arg == "comp") slot_ = (slot_ + 1) % SLOT_COUNT;
  else if (arg.starts_with("eq")) eq_ = std::clamp<long>(atol(str::sub(arg, 2).c_str()), 0, EQ_COUNT - 1);
  else if (arg.starts_with("comp")) slot_ = std::clamp<long>(atol(str::sub(arg, 4).c_str()), 0, SLOT_COUNT - 1);
  else return;
  save();
}

std::string status()
{
  load();
  RadioBeat b = Radio_Beat();
  char s[120];
  snprintf(s, sizeof(s), "\"companion\":\"%s\",\"eq\":\"%s\",\"beat\":%s,\"bpm\":%.0f,\"beat_sure\":%.2f", SLOT_KEYS[slot_],
           EQ_KEYS[eq_], b.on ? "true" : "false", b.bpm, b.strength);
  return s;
}

}  // namespace radio_looks

#endif
