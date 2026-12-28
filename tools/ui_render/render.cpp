// Host render harness: every native screen in every theme into a 640x172 RGB565 frame; prints one hash per frame and
// (with an output dir) writes each frame as PPM. Used to show a refactor of the screens is pixel-identical.
#include "lvgl.h"
#include "ui/screens/screens.h"
#include "ui/components/banner.h"
#include "ui/components/volume_overlay.h"
#include "ui/components/brightness_overlay.h"
#include "ui/theme/styles.h"
#include "ui/screens/degraded.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static constexpr int W = 640, H = 172;
static uint16_t fb[W * H];
static lv_display_t *disp;
static lv_obj_t *native;
static uint32_t tick_ms = 1000;
static const char *outdir;

namespace ui {
lv_obj_t *nativeLayer() { return native; }
}

static void flush(lv_display_t *d, const lv_area_t *, uint8_t *) { lv_display_flush_ready(d); }

static void emit(const char *theme, const char *name)
{
  uint64_t h = 1469598103934665603ULL;
  const uint8_t *p = (const uint8_t *)fb;
  for (size_t i = 0; i < sizeof(fb); i++) h = (h ^ p[i]) * 1099511628211ULL;
  printf("%-6s %-22s %016llx\n", theme, name, (unsigned long long)h);
  if (!outdir) return;
  char path[512];
  snprintf(path, sizeof path, "%s/%s_%s.ppm", outdir, theme, name);
  FILE *f = fopen(path, "wb");
  fprintf(f, "P6 %d %d 255\n", W, H);
  for (int i = 0; i < W * H; i++) {
    uint16_t c = fb[i];
    uint8_t rgb[3] = { (uint8_t)((c >> 11) << 3), (uint8_t)(((c >> 5) & 63) << 2), (uint8_t)((c & 31) << 3) };
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

static void shot(const char *theme, const char *name)
{
  lv_obj_invalidate(lv_screen_active());
  lv_timer_handler();
  lv_display_refr_timer(nullptr);
  emit(theme, name);
}

static uint16_t pic[W * H], pic2[W * H];
static uint16_t cells[W * H];

static void raster(void *, uint16_t *out, int stride, int x0, int y0, int x1, int y1)
{
  for (int y = y0; y < y1; y++)
    for (int x = x0; x < x1; x++) out[(y - y0) * stride + (x - x0)] = (uint16_t)((x * 7) ^ (y * 131));
}

static void all(const char *tn)
{
  using namespace ui::screens;
  model::ClockView c;
  c.time = "12:34"; c.second = 56; c.period = "24H"; c.weekday = "WED"; c.weekday_long = "WEDNESDAY"; c.date = "16 DEC";
  c.date_line = "WED 16 DEC"; c.alarm_time = "07:00"; c.alarm_label = "ALARM"; c.alarm_on = true; c.alarm_lit = true;
  c.battery = 77; c.cursor = true; c.update = "v1.2.0"; c.new_label = "NEW"; c.update_line = "NEW v1.2.0"; c.batt_label = "BATT ";
  clock(c, nullptr); shot(tn, "clock");
  clock(c, pic); shot(tn, "clock_art");
  c.ringing = true; c.alarm_label = "WAKE UP!"; c.charging = true; c.update.clear();
  clock(c, nullptr); shot(tn, "clock_ring");

  model::TimerView t;
  static const char *btn[5] = { "-1", "+1", "+5", "+10 MIN", "RESET" };
  t.digits = " 9:41"; t.title = "TIMER"; t.setting = "SET 10:00"; t.state_line = "RUNNING";
  for (int i = 0; i < 5; i++) t.buttons[i] = btn[i];
  t.state = model::TimerView::State::Running; t.armed = true; t.progress = 420;
  timer(t, pic, true); shot(tn, "timer");
  t.state = model::TimerView::State::Done; t.digits_lit = false;
  timer(t, nullptr, true); shot(tn, "timer_done");

  model::WeatherView w;
  w.valid = true; w.temp = "12"; w.condition = "CLOUDY"; w.hum_line = "HUM 60%"; w.wind_line = "WIND 12";
  w.compact_line = "60%  12 KM/H"; w.sky = model::Sky(2);
  for (int i = 0; i < 3; i++) {
    w.days[i].shown = true; w.days[i].sky = model::Sky(i + 1); w.days[i].name = i ? "THU" : "WED";
    w.days[i].t_max = "14"; w.days[i].t_min = "3"; w.days[i].rain = "RAIN 62%"; w.days[i].rain_hot = i == 1;
  }
  WeatherArt wa; wa.picture = pic; wa.picture_changed = true; wa.sky = cells; wa.sky_unlit = 0x0841;
  weather(w, wa); shot(tn, "weather");
  forecast(w); shot(tn, "forecast");

  model::RadioView r;
  r.channel = "CH 03"; r.genre = "ROCK"; r.station = "RADIO TEST STATION"; r.time = "12:34";
  r.line = "SOME ARTIST - SOME TITLE"; r.line_narrow = "SOME ARTIST"; r.volume_label = "VOL"; r.playing = true;
  r.station_index = 2; r.station_count = 9; r.group = 1; r.groups = 5;
  const char *g[5] = { "POP", "ROCK", "JAZZ", "NEWS", "CHILL" };
  for (int i = 0; i < 5; i++) r.genres[i] = g[i];
  for (int i = 0; i < r.BANDS; i++) { r.level[i] = (uint8_t)(i % 11); r.peak[i] = (uint8_t)std::min(10, i % 11 + 1); }
  RadioArt ra; ra.picture = pic; ra.picture_changed = true; ra.companion = cells; ra.unlit = 0x0841;
  for (auto eq : { model::RadioView::Eq::Bars, model::RadioView::Eq::Peaks, model::RadioView::Eq::Mirror,
                   model::RadioView::Eq::Vu, model::RadioView::Eq::Scope }) {
    r.eq = eq;
    for (int i = 0; i < r.TRACE; i++) r.trace[i] = (int8_t)((i * 13) % 200 - 100);
    r.needle[0] = 0.3f; r.needle[1] = 0.7f;
    radio(r, ra);
    char n[32]; snprintf(n, sizeof n, "radio_eq%d", (int)eq); shot(tn, n);
  }
  r.volume = 64; r.failed = true; r.playing = false; r.companion = false;
  radio(r, ra); shot(tn, "radio_vol");

  model::SceneView sv; sv.corner = "12:34  5C"; sv.corner_y = 8; sv.corner_ink = 0xFFCC00;
  SceneArt sa; sa.raster = raster;
  scene(sv, sa); shot(tn, "scene");
  sv.frame = false; scene(sv, sa); shot(tn, "scene_noframe");

  static const char *icon[] = { "#..#", ".##.", "#..#" };
  model::MenuView m; m.n = 5;
  const char *mn[5] = { "LEVEL", "COIN", "BREATHE", "SCORE", "LAMP" };
  for (int i = 0; i < 5; i++) { m.tiles[i].name = mn[i]; m.tiles[i].icon = icon; m.tiles[i].icon_rows = 3; }
  menu(m); shot(tn, "menu");

  model::ToolView tv;
  tv.kind = model::ToolView::Kind::Level; tv.level.ax = 1.5f; tv.level.ay = -0.7f; tv.level.title = "SPIRIT LEVEL";
  tv.level.note = "ZERO SET"; tv.level.note_hot = true; tv.level.axes = "X / Y";
  tool(tv); shot(tn, "tool_level");
  tv.kind = model::ToolView::Kind::Coin; tv.coin.c = 0.6f; tv.coin.hop = 5; tv.coin.letter = "H"; tv.coin.word = "HEADS";
  tv.coin.hint = "OR SHAKE IT"; tv.coin.heads = "HEADS 3"; tv.coin.tails = "TAILS 2"; tv.coin.last = 0;
  tool(tv); shot(tn, "tool_coin");
  tv.kind = model::ToolView::Kind::Breathe; tv.breathe.size = 60; tv.breathe.head = "BREATHE IN"; tv.breathe.sub = "BOX 4-4-4-4";
  tv.breathe.seconds = "3"; tv.breathe.cycles = "CYCLES 2"; tv.breathe.beep_line = "BEEP ON"; tv.breathe.running = true;
  tool(tv); shot(tn, "tool_breathe");
  tv.kind = model::ToolView::Kind::Score; tv.score.left = 12; tv.score.right = 7; tv.score.key = "RESET";
  tool(tv); shot(tn, "tool_score");
  tv.kind = model::ToolView::Kind::Lamp; tv.lamp.rgb = 0x336699; tv.lamp.name_shown = true; tv.lamp.name = "BLUE";
  tool(tv); shot(tn, "tool_lamp");

  model::BlackjackView b;
  BlackjackArt ba;
  b.stage = model::BlackjackView::Stage::Start; b.title = "21"; b.hands = "10 HANDS"; b.main = "DEAL";
  b.buttons_on = true;
  blackjack(b, ba); shot(tn, "bj_start");
  b.stage = model::BlackjackView::Stage::Table; b.n_dealer = 2; b.n_player = 3;
  for (int i = 0; i < 3; i++) {
    b.player[i].rank = (int8_t)(i * 4); b.player[i].suit = (int8_t)i; b.player[i].shown = true;
    if (i < 2) { b.dealer[i].rank = (int8_t)(12 - i); b.dealer[i].suit = (int8_t)(3 - i); b.dealer[i].shown = true; }
  }
  b.dealer[1].down = true; b.player[2].slide = 0.5f;
  b.dealer_total = "10"; b.player_total = "7/17"; b.player_wins = 2; b.dealer_wins = 1;
  for (int i = 0; i < b.HANDS; i++) b.pips[i] = model::BlackjackView::Pip(i % 5);
  b.you = "YOU"; b.house = "HOUSE"; b.one_button = false; b.hit = "HIT"; b.stand = "STAND"; b.bubble = "YOUR MOVE";
  b.pose = 2;
  blackjack(b, ba); shot(tn, "bj_table");
  b.result = "YOU WIN"; b.result_hot = true; b.one_button = true; b.main = "NEXT"; b.bubble.clear(); b.stand_ring = true;
  blackjack(b, ba); shot(tn, "bj_result");
  b.stage = model::BlackjackView::Stage::Over; b.match = "HOUSE WINS"; b.match_hot = true;
  blackjack(b, ba); shot(tn, "bj_over");

  model::RunnerView rv; rv.score = "00123"; rv.hi = "HI 00456"; rv.zone = "DESERT";
  rv.panel = model::RunnerView::Panel::Ready; rv.title = "RUNNER"; rv.line1 = "TAP TO JUMP"; rv.line2 = "HOLD: HIGH";
  RunnerArt rna; rna.raster = raster;
  runner(rv, rna); shot(tn, "runner");
  rv.panel = model::RunnerView::Panel::Dead; rv.title = "GAME OVER"; rv.line2.clear(); rv.world_moved = true;
  runner(rv, rna); shot(tn, "runner_dead");

  model::InfoView iv; iv.title = "SYSTEM"; iv.status.batt_pct = 80; iv.status.wifi_bars = 2; iv.rows = 8; iv.left_rows = 4;
  for (int i = 0; i < 8; i++) { iv.label[i] = "LABEL" + std::to_string(i); iv.value[i] = "VALUE " + std::to_string(i * 37); }
  iv.hint = "TAP: BACK";
  info(iv); shot(tn, "info");
  model::MessageView mv; mv.title = "MESSAGE"; mv.status.batt_pct = 50; mv.status.charging = true; mv.text = "HELLO\nWORLD FROM HOST";
  mv.hint = "TAP: BACK TO THE CLOCK";
  message(mv); shot(tn, "message");
  mv.title.clear(); message(mv); shot(tn, "message_full");
  model::NoticeView nv; nv.title = "BATTERY EMPTY"; nv.line = "Charge it, then press PWR";
  notice(nv); shot(tn, "notice");
  model::SetupView su; su.title = "WI-FI SETUP"; su.steps[0] = "1. JOIN"; su.steps[1] = "2. OPEN"; su.steps[2] = "3. PICK";
  su.steps[3] = "4. SAVE"; su.network = "PHOSPHOR-1234"; su.footer = "IF NO PAGE OPENS, GO TO 192.168.4.1";
  su.qr = "WIFI:T:nopass;S:PHOSPHOR-1234;;";
  setup(su); shot(tn, "setup");
  image(pic); shot(tn, "image");

  model::SettingsView st; st.count = 9; st.top = 1; st.sel = 2;
  for (int i = 0; i < st.ROWS; i++) st.rows[i] = "ITEM " + std::to_string(i + 1);
  st.what = "BRIGHTNESS"; st.value = "80%"; st.note = "AUTO AT NIGHT"; st.meter = 80;
  settings(st); shot(tn, "settings_value");
  st.panel = model::SettingsView::Panel::Lines; st.title = "ABOUT"; st.corner = "1/3";
  for (int i = 0; i < 4; i++) st.lines[i] = "LINE " + std::to_string(i);
  st.first_lit = true; st.qr = "https://example.com";
  settings(st); shot(tn, "settings_lines");

  clock(c, nullptr);
  ui::components::volumeShow(*ui::screens::themeDef(), 40, "VOL"); shot(tn, "ov_volume");
  ui::components::volumeHide();
  ui::components::bannerShow(*ui::screens::themeDef(), "NEW STATION"); shot(tn, "ov_banner");
  ui::components::bannerHide();
  static const int lv[4] = { 10, 40, 70, 100 };
  ui::components::brightnessShow(70, lv, 4, "LIGHT"); shot(tn, "ov_bright");
  ui::components::brightnessHide();
}

int main(int argc, char **argv)
{
  outdir = argc > 1 ? argv[1] : nullptr;
  for (int i = 0; i < W * H; i++) { pic[i] = (uint16_t)(i * 2654435761u >> 16); pic2[i] = (uint16_t)i; cells[i] = (uint16_t)(i * 97); }
  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return tick_ms; });
  disp = lv_display_create(W, H);
  lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(disp, fb, nullptr, sizeof fb, LV_DISPLAY_RENDER_MODE_DIRECT);
  lv_display_set_flush_cb(disp, flush);
  lv_display_delete_refr_timer(disp);
  lv_obj_t *scr = lv_display_get_screen_active(disp);
  lv_obj_set_scrollable(scr, false);
  native = lv_obj_create(scr);
  lv_obj_remove_style_all(native);
  lv_obj_set_clickable(native, false);
  lv_obj_set_scrollable(native, false);
  lv_obj_set_size(native, W, H);
  const struct { ui::theme::Id id; const char *n; } th[] = {
    { ui::theme::Id::Vfd, "vfd" }, { ui::theme::Id::C64, "c64" }, { ui::theme::Id::Amiga, "amiga" }, { ui::theme::Id::Atari, "atari" } };
  for (auto &t : th) {
    ui::screens::setTheme(ui::theme::def(t.id));
    all(t.n);
  }
  // Back to the first theme: the switch path itself (styles rebuilt over a used set).
  ui::screens::setTheme(ui::theme::def(ui::theme::Id::Vfd));
  all("vfd2");
  // The Degraded pages (no LVGL): drawn straight into the picture.
  for (auto &t : th) {
    const ui::theme::ThemeDef &d = ui::theme::def(t.id);
    ui::screens::degradedClock(fb, d, "12:34", "PONIEDZIAŁEK 28 GRUDNIA 2026");
    emit(t.n, "deg_clock");
    ui::screens::degradedPage(fb, d, "INFO", "IP: 192.168.4.1\nFIRMWARE: 1.2.3\nŻÓŁĆ ĞÜŞ abc", "Tap to go back");
    emit(t.n, "deg_page");
    ui::screens::degradedPage(fb, d, "", "A message without a title, long enough to wrap onto a second line here", "");
    emit(t.n, "deg_message");
  }
  return 0;
}
