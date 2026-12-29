#include "ui_model.h"

namespace model {

Nav nav_state;

#define N_(en) en  // marks text for the translation tables (tools/check_i18n.py); translated by the caller

const PageInfo PAGES[PAGE_COUNT] = {
  { Page::Clock, "clock", N_("CLOCK"), false },
  { Page::Radio, "radio", N_("RADIO"), true },
  { Page::Weather, "weather", N_("WEATHER"), true },
  { Page::Timer, "timer", N_("TIMER"), true },
  { Page::Study, "study", N_("FOCUS"), true },
  { Page::Hourglass, "hourglass", N_("HOURGLASS"), true },
  { Page::Aquarium, "aquarium", N_("FISH TANK"), true },
  { Page::Snow, "snow", N_("SNOW"), true },
  { Page::Fire, "fire", N_("FIREPLACE"), true },
  { Page::Sea, "sea", N_("LIGHTHOUSE"), true },
  { Page::Wave, "wave", N_("SHIP"), true },
  { Page::Lava, "lava", N_("LAVA LAMP"), true },
  { Page::Tools, "tools", N_("TOOLS"), true },
  { Page::Play, "play", N_("PLAY"), true },
  { Page::Settings, "settings", N_("SETTINGS"), false },
};

struct HintRow {
  Page page;
  const char *en;  // same wording as the Settings > Help pages
};
static const HintRow HINTS[] = {
  { Page::Clock, N_("TAP THE BELL: ALARM ON/OFF") },
  { Page::Radio, N_("TAP: PLAY / STOP") },
  { Page::Weather, N_("SWIPE LEFT/RIGHT: NEXT PAGE") },
  { Page::Timer, N_("TAP: START / PAUSE") },
  { Page::Study, N_("TAP: START / PAUSE") },
  { Page::Hourglass, N_("HOURGLASS: TILT TO POUR") },
  { Page::Aquarium, N_("FISH TANK: TAP TO FEED") },
  { Page::Snow, N_("SNOW: TAP OR SHAKE TO STIR") },
  { Page::Fire, N_("FIREPLACE: TAP, CAT WAKES") },
  { Page::Sea, N_("LIGHTHOUSE: TAP, BIG WAVE") },
  { Page::Wave, N_("SHIP: TAP THE WATER") },
  { Page::Lava, N_("LAVA LAMP: TAP, NEW COLORS") },
  { Page::Tools, N_("TOOLS: TAP A TILE TO OPEN IT") },
  { Page::Play, N_("PLAY: TAP A TILE TO OPEN IT") },
  { Page::Settings, N_("SWIPE UP/DOWN: PICK AN ITEM") },
};

int ringIndex(Page p)
{
  for (int i = 0; i < PAGE_COUNT; i++) {
    if (PAGES[i].page == p) return i;
  }
  return -1;
}

bool ambient(Page p)
{
  return p == Page::Clock || p == Page::Weather || p == Page::Aquarium || p == Page::Snow || p == Page::Fire ||
         p == Page::Sea || p == Page::Wave || p == Page::Lava;
}

const char *hintFor(Page p)
{
  for (const HintRow &h : HINTS) {
    if (h.page == p) return h.en;
  }
  return nullptr;
}

bool listed(int i, const RingFilter &f)
{
  if (PAGES[i].page == Page::Tools) return f.tools_listed;
  if (PAGES[i].page == Page::Play) return f.play_listed;
  return true;
}

bool inRing(int i, const RingFilter &f)
{
  if (!listed(i, f)) return false;
  return !(PAGES[i].can_hide && (f.hidden & (1u << i)));
}

Page step(Page cur, int dir, const RingFilter &f)
{
  int idx = ringIndex(cur);
  if (idx < 0) idx = 0;
  // Clock and Settings cannot be hidden, so the loop always ends.
  do {
    idx = (idx + dir + PAGE_COUNT) % PAGE_COUNT;
  } while (!inRing(idx, f));
  return PAGES[idx].page;
}

bool AutoPage::tick(int64_t now, Page cur, int minutes, bool ringing, const RingFilter &f, Page &next)
{
  if (!minutes || ringing || !ambient(cur)) return false;
  int64_t per = minutes * 60000LL;
  if (now - last_touch_ < per || now - last_cycle_ < per) return false;
  last_cycle_ = now;
  int idx = ringIndex(cur);
  if (idx < 0) idx = 0;
  for (int k = 1; k < PAGE_COUNT; k++) {
    int j = (idx + k) % PAGE_COUNT;
    if (ambient(PAGES[j].page) && inRing(j, f)) {
      next = PAGES[j].page;
      return true;
    }
  }
  return false;
}

const char *Hints::enter(Page p)
{
  uint32_t bit = 1u << (int)p;
  if (seen & bit) return nullptr;
  const char *h = hintFor(p);
  if (h) seen |= bit;
  return h;
}

uint32_t Hints::migrate(uint16_t old_bits)
{
  static const Page OLD[] = { Page::Clock, Page::Radio, Page::Weather, Page::Timer, Page::Study, Page::Hourglass,
                              Page::Aquarium, Page::Snow, Page::Fire, Page::Sea, Page::Wave, Page::Lava, Page::Settings };
  uint32_t seen = 0;
  for (int i = 0; i < 13; i++) {
    if (old_bits & (1 << i)) seen |= 1u << (int)OLD[i];
  }
  return seen;
}

int volumeStep(int volume, bool up) { return up ? (volume < 20 ? 5 : 10) : (volume <= 20 ? -5 : -10); }

Route route(Gesture g, const RouteIn &in, int &arg)
{
  arg = 0;
  if (in.prompt_on && g == Gesture::Tap) return Route::AcceptPrompt;
  if (in.ringing) return Route::StopAlarm;
  if (in.timer_done) return Route::SilenceTimer;
  if (in.app_open && !in.app_declined) return Route::ToApp;
  switch (g) {
    case Gesture::SwipeLeft: return Route::NextPage;
    case Gesture::SwipeRight: return Route::PrevPage;
    case Gesture::SwipeUp:
    case Gesture::SwipeDown: {
      bool up = g == Gesture::SwipeUp;
      if (in.page == Page::Settings) {
        arg = up ? 1 : -1;  // finger up = further down the list
        return Route::SettingsStep;
      }
      arg = volumeStep(in.volume, up);
      return Route::Volume;
    }
    case Gesture::LongPress: return Route::PageHold;
    case Gesture::Tap: break;
  }
  return Route::PageTap;
}

}  // namespace model
