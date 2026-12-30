#ifdef BOARD_TOUCH349

// The Tools and Play menus and the app opened from one (from Apps.cpp, GUI refactor stage 4). To add an app: define an
// App (tool_apps.cpp has five, game_apps.cpp three) and list it in TOOLS or PLAY here.

#include "ui_model.h"
#include <cstring>
#include <algorithm>
#include "host.h"
#include "../app/lang/Lang.h"
#include "../app/radio/Radio.h"

namespace model {

namespace apps {
namespace {

const App *const TOOLS[] = { &APP_LEVEL, &APP_COIN, &APP_BREATHE, &APP_SCORE, &APP_LAMP };
// The Play page joins the ring once this lists a game.
const App *const PLAY[] = {
  &APP_FENER,
  &APP_BLACKJACK,
  &APP_RUNNER,
};
constexpr int TOOLS_COUNT = sizeof(TOOLS) / sizeof(TOOLS[0]);
constexpr int PLAY_COUNT = sizeof(PLAY) / sizeof(PLAY[0]);
constexpr int MAX_TILES = 6;

const App *const *menuList(Page m, int &n)
{
  if (m == Page::Play) {
    n = PLAY_COUNT;
    return PLAY;
  }
  n = TOOLS_COUNT;
  return TOOLS;
}

const App *cur = nullptr;
Page from_menu = Page::Tools;
bool radio_paused = false;

const App *find(const char *key, Page &menu)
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

// Ends the app (exit callback, radio back); the caller decides which page is shown next.
void finish()
{
  if (!cur) return;
  if (cur->exit) cur->exit();
  cur = nullptr;
  if (radio_paused) {
    radio_paused = false;
    Radio_Play(Radio_Station());
  }
}

}  // namespace

int count(Page menu)
{
  int n;
  menuList(menu, n);
  return n;
}

// ---------------------------------------------------------------------------------------------------------------------
// Menu
// ---------------------------------------------------------------------------------------------------------------------

void menuView(Page menu, MenuView &v)
{
  int n;
  const App *const *list = menuList(menu, n);
  v.n = std::min(n, MenuView::MAX);
  for (int i = 0; i < v.n; i++) v.tiles[i] = { T(list[i]->en), list[i]->icon, list[i]->icon_rows };
}

void tapMenu(Page menu, int x, int)
{
  int n;
  const App *const *list = menuList(menu, n);
  n = std::min(n, MAX_TILES);
  if (n <= 0) return;
  int i = host().menu_tile(n, x);
  if (i < 0) return;
  open(list[i]->key);
}

// ---------------------------------------------------------------------------------------------------------------------
// Running an app
// ---------------------------------------------------------------------------------------------------------------------

bool active() { return cur != nullptr; }
bool fullScreen() { return cur && cur->full_screen; }
const char *key() { return cur ? cur->key : ""; }
AppScreen screen() { return cur ? cur->screen : AppScreen::Tool; }

bool open(const char *key)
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
  nav().page = Page::App;
  nav().until_ms = 0;
  host().changed();
  return true;
}

void close()
{
  finish();
  if (nav().page == Page::App) nav().page = from_menu;
  host().changed();
}

bool toolView(ToolView &v)
{
  if (!cur || !cur->view) return false;
  cur->view(v);
  return true;
}

bool gesture(Gesture g, int x, int y)
{
  if (!cur) return false;
  if (g == Gesture::SwipeLeft || g == Gesture::SwipeRight) {
    if (cur->swipes_locked && cur->swipes_locked()) return true;  // a game in play: a sideways slide is no exit
    close();
    return true;
  }
  return cur->gesture && cur->gesture(g, x, y);
}

bool touchDown(int x, int y) { return cur && cur->touch_down && cur->touch_down(x, y); }

void tick()
{
  if (!cur) {
    if (nav().page == Page::App) {  // /page app without an app: the menu
      nav().page = Page::Tools;
      host().changed();
    }
    return;
  }
  if (nav().page != Page::App) {  // the page was changed from outside (alarm, /page): the app is over
    finish();
    return;
  }
  if (cur->tick) cur->tick();
}

void touch(bool down, int x, int y)
{
  if (cur && cur->touch && nav().page == Page::App) cur->touch(down, x, y);
}

uint32_t frameMs()
{
  if (!cur) return 0;
  return cur->frame_ms ? cur->frame_ms() : 50;
}

}  // namespace apps
}  // namespace model

#endif
