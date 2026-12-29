#ifdef BOARD_TOUCH349

#include "Apps.h"
#include <math.h>
#include <string.h>
#include <algorithm>
#include "../../src/core/state.h"
#include "../../src/app/radio/Radio.h"
#include "GameBlackjack.h"
#include "GameRunner.h"
#include "../../src/app/settings/Settings.h"
#include "Theme.h"
#include "GameFener.h"
#include "ToolApps.h"
#include "../../src/ui/scenes/surface.h"
#include "../../src/ui/screens/menu_screen.h"


static const App *const TOOLS[] = { &APP_LEVEL, &APP_COIN, &APP_BREATHE, &APP_SCORE, &APP_LAMP };
// The Play page joins the ring once this lists a game.
static const App *const PLAY[] = {
  &APP_FENER,
  &APP_BLACKJACK,
  &APP_RUNNER,
};
static constexpr int TOOLS_COUNT = sizeof(TOOLS) / sizeof(TOOLS[0]);
static constexpr int PLAY_COUNT = sizeof(PLAY) / sizeof(PLAY[0]);
static constexpr int MAX_TILES = 6;

static const App *const *menuList(Page m, int &n)
{
  if (m == Page::Play) {
    n = PLAY_COUNT;
    return PLAY;
  }
  n = TOOLS_COUNT;
  return TOOLS;
}

int Apps_Count(Page menu)
{
  int n;
  menuList(menu, n);
  return n;
}

// ---------------------------------------------------------------------------------------------------------------------
// Menu
// ---------------------------------------------------------------------------------------------------------------------

using ui::screens::TILE_GAP;
using ui::screens::tileSpan;
static constexpr int EDGE = ui::screens::TILE_EDGE;

void Apps_Disc(int cx, int cy, int r, uint16_t color)
{
  for (int dy = -r; dy <= r; dy++) {
    int dx = (int)sqrtf((float)(r * r - dy * dy) + 0.5f);
    ui::fx::canvasFill(surface::canvas(), cx - dx, cy + dy, 2 * dx + 1, 1, color);
  }
}

void Apps_MenuView(Page menu, model::MenuView &v)
{
  int n;
  const App *const *list = menuList(menu, n);
  v.n = std::min(n, model::MenuView::MAX);
  for (int i = 0; i < v.n; i++) v.tiles[i] = { T(list[i]->en), list[i]->icon, list[i]->icon_rows };
}

void Apps_TapMenu(Page menu, int x, int y)
{
  int n;
  const App *const *list = menuList(menu, n);
  n = std::min(n, MAX_TILES);
  if (n <= 0) return;
  int x0, w;
  tileSpan(0, n, x0, w);
  int i = std::clamp((x - x0 + TILE_GAP / 2) / (w + TILE_GAP), 0, n - 1);
  if (x < x0 - EDGE) return;
  Apps_Open(list[i]->key);
}

// ---------------------------------------------------------------------------------------------------------------------
// Running an app
// ---------------------------------------------------------------------------------------------------------------------

static const App *cur = nullptr;
static Page from_menu = Page::Tools;
static bool radio_paused = false;

bool Apps_Active() { return cur != nullptr; }
bool Apps_FullScreen() { return cur && cur->full_screen; }
const char *Apps_Key() { return cur ? cur->key : ""; }

static const App *find(const char *key, Page &menu)
{
  for (int m = 0; m < 2; m++) {
    Page mm = m ? Page::Play : Page::Tools;
    int n;
    const App *const *list = menuList(mm, n);
    for (int i = 0; i < n; i++) {
      if (!strcmp(list[i]->key, key)) {
        menu = mm;
        return list[i];
      }
    }
  }
  return nullptr;
}

bool Apps_Open(const char *key)
{
  Page menu;
  const App *a = find(key, menu);
  if (!a) return false;
  if (cur) {  // another one is open (a /cmd): close it quietly first
    if (cur->exit) cur->exit();
    cur = nullptr;
  }
  from_menu = menu;
  cur = a;
  radio_paused = false;
  if (a->needs_speaker && Radio_Active()) {
    radio_paused = true;
    Radio_Stop();
  }
  if (a->enter) a->enter();
  model::nav().page = Page::App;
  model::nav().until_ms = 0;
  state.dirty = true;
  return true;
}

// Ends the app (exit callback, radio back); the caller decides which page is shown next.
static void finish()
{
  if (!cur) return;
  if (cur->exit) cur->exit();
  cur = nullptr;
  if (radio_paused) {
    radio_paused = false;
    Radio_Play(Radio_Station());
  }
}

void Apps_Close()
{
  finish();
  if (model::nav().page == Page::App) model::nav().page = from_menu;
  state.dirty = true;
}


bool Apps_ToolView(model::ToolView &v)
{
  if (!cur || !cur->view) return false;
  cur->view(v);
  return true;
}

bool Apps_Show() { return cur && cur->show && cur->show(); }

bool Apps_Gesture(Gesture g, int x, int y)
{
  if (!cur) return false;
  if (g == Gesture::SwipeLeft || g == Gesture::SwipeRight) {
    if (cur->swipes_locked && cur->swipes_locked()) return true;  // a game in play: a sideways slide is no exit
    Apps_Close();
    return true;
  }
  return cur->gesture && cur->gesture(g, x, y);
}

bool Apps_TouchDown(int x, int y) { return cur && cur->touch_down && cur->touch_down(x, y); }

void Apps_Tick()
{
  if (!cur) {
    if (model::nav().page == Page::App) {  // /page app without an app: the menu
      model::nav().page = Page::Tools;
      state.dirty = true;
    }
    return;
  }
  if (model::nav().page != Page::App) {  // the page was changed from outside (alarm, /page): the app is over
    finish();
    return;
  }
  if (cur->tick) cur->tick();
}

void Apps_Touch(bool down, int x, int y)
{
  if (cur && cur->touch && model::nav().page == Page::App) cur->touch(down, x, y);
}

uint32_t Apps_FrameMs()
{
  if (!cur) return 0;
  return cur->frame_ms ? cur->frame_ms() : 50;
}

#endif
