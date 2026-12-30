#pragma once
// What each native screen shows (02-target-architecture.md 4.4 "views"): plain values, texts already translated, built
// by the owner of the application state for the screen to draw. Pure C++, no LVGL.
#include <cstdint>
#include <string>

struct WeatherNow;
enum class Sky;
namespace app {
class Alarm;
class EggTimer;
class Level;
class Coin;
class Breathe;
class Score;
class Lamp;
struct Tilt;
}
namespace app::games {
class Blackjack;
class Fener;
class Runner;
}

namespace model {

struct ClockView {
  std::string time;        // "HH:MM" (24 h or 12 h, as set)
  int second = 0;
  std::string period;      // "24H", "AM" or "PM"
  bool h24 = true;
  std::string weekday, weekday_long, date;  // "WED", "WEDNESDAY", "16 DEC"
  std::string date_line;   // the one-line date ("WED 16 DEC")
  std::string alarm_time;  // "HH:MM"
  std::string alarm_label; // "ALARM", or "WAKE UP!" while it rings
  bool alarm_on = false, alarm_lit = false, ringing = false;
  bool cursor = false;     // the C64 cursor's blink phase
  int battery = -1;        // percent, -1: no battery reading
  bool charging = false;
  std::string update;      // a newer release's tag, empty if none
  std::string new_label;   // "NEW" (translated)
  std::string update_line; // "NEW v1.2.0" (translated), the C64's notice
  std::string batt_label;  // "BATT " (translated)
};

// The egg timer page (batch 3a).
struct TimerView {
  enum class State : uint8_t { Idle, Running, Paused, Done };
  std::string digits;      // " M:SS" or "MM:SS", five characters
  std::string title;       // "TIMER"
  std::string setting;     // "SET 10:00"
  std::string state_line;  // "TAP: START", "RUNNING", ...
  const char *buttons[5] = {};  // -1, +1, +5, +10 MIN and RESET (translated)
  State state = State::Idle;
  bool digits_lit = true;  // blink phase: paused or done blink the digits
  bool state_lit = true;   // done blinks the state line too
  bool armed = false;      // a time is set (the idle line says start, not pick)
  int progress = 0;        // 0..1000 of the set time gone
};

// "14:05", or "02:05" on the 12-hour clock; "M:SS" (negative: 0:00).
std::string hhmm(int hour, int minute, bool h24);
std::string mss(int32_t secs);

// The clock page's inputs besides the alarm: the local time and what the status corner shows.
struct ClockIn {
  int weekday = 0, day = 1, month = 1, hour = 0, minute = 0, second = 0;  // weekday 0 = Sunday
  bool h24 = true;
  int battery = -1;  // percent, -1: no reading
  bool charging = false;
  std::string update;  // a newer release's tag, empty if none
};
void clockView(const ClockIn &in, const app::Alarm &alarm, int64_t now_ms, ClockView &v);
void timerView(const app::EggTimer &timer, int32_t left_ms, int64_t now_ms, TimerView &v);

// The weather page (batch 3a). Sky follows the weather service's order.
enum class Sky : uint8_t { Unknown, Clear, PartCloud, Cloud, Fog, Drizzle, Rain, Shower, Snow, Storm };

struct WeatherView {
  bool valid = false;
  std::string temp;        // "%2d" or "--"
  std::string condition;   // the sky's name, or "WAIT"
  std::string hum_line, wind_line;  // "HUM 60%", "WIND 12"
  std::string compact_line;          // "60%  12 KM/H", when the condition takes the line
  Sky sky = Sky::Unknown;
  bool day = true;
  struct Day {
    bool shown = false;
    Sky sky = Sky::Unknown;
    std::string name, t_max;  // "WED", "12"
    std::string t_min;        // the forecast view (a tap on the page): the low, "3"
    std::string rain;         // "RAIN 62%", empty when unknown
    bool rain_hot = false;    // 50 % or more
  } days[3];
};

// sky and day: what is shown (the /cmd sky preview may replace the service's); fahrenheit: the unit setting.
void weatherView(const WeatherNow &w, ::Sky sky, bool day, bool fahrenheit, WeatherView &v);

// The radio page (batch 3a): the station, what plays, the tuning dial, the genre presets and the visualizer.
struct RadioView {
  static constexpr int BANDS = 14, TRACE = 128, GROUPS = 7;
  enum class Eq : uint8_t { Bars, Peaks, Mirror, Vu, Scope };  // the visualizer look (NVS radio/eq)
  std::string channel, genre, station, time;  // "CH 03", "ROCK", the station's name, "HH:MM"
  std::string line;         // under the name: the stream title, "LIVE", "STOPPED · TAP TO PLAY", ...
  std::string line_narrow;  // the same in fewer cells (the machine fonts' 16 px cells)
  std::string volume_label; // "VOL"
  int volume = -1;          // 0..100 while it changes (shown instead of the line), else -1
  bool playing = false, failed = false;
  bool companion = true;    // the companion (dancers, cassette) sits left of the visualizer
  int station_index = 0, station_count = 1;
  int group = 0, groups = 0;
  std::string genres[GROUPS];  // the presets' keys, upper case
  Eq eq = Eq::Bars;
  uint8_t level[BANDS] = {}, peak[BANDS] = {};  // 0..10 (bars and peaks fall slowly)
  float needle[2] = {};     // VU needles 0..1 (with their ballistics)
  int8_t trace[TRACE] = {}; // the scope's wave, -100..100
};

// An ambient scene (aquarium, snow globe, fire, sea, wave, lava, hourglass, study): the picture is the scene's own
// (a pixel surface the board rasterises); the page adds the corner text and the theme's frame.
struct SceneView {
  std::string corner;      // the time (and the temperature); "" none
  int corner_y = 0;        // its top on the 640x172 screen; right-aligned 12 px from the right edge
  uint32_t corner_ink = 0; // 0xRRGGBB, chosen by the scene against its picture
  bool frame = true;       // the theme's border (the hourglass stands alone on black)
};

// The Tools and Play menus (batch 3c): one tile per app, in the list's order.
struct MenuView {
  static constexpr int MAX = 6;
  struct Tile {
    const char *name = "";            // translated
    const char *const *icon = nullptr;  // rows of '#' and '.', one 4 px block each (static tables)
    int icon_rows = 0;
  };
  Tile tiles[MAX];
  int n = 0;
};

// One tool of the Tools page (batch 3c): its kind and what its screen shows. Texts translated.
struct ToolView {
  enum class Kind : uint8_t { Level, Coin, Breathe, Score, Lamp };
  Kind kind = Kind::Level;
  struct Level {
    float ax = 0, ay = 0;      // degrees, relative to the zero
    bool level = false;        // within half a degree on both
    std::string title;         // "SPIRIT LEVEL"
    std::string note;          // "ZERO SET", "ZERO CLEARED", "LEVEL" or ""
    bool note_hot = false;     // the note in the accent (zero notes), else the level word
    std::string axes;          // "X / Y" lying flat, "X / Z" on its edge
  } level;
  struct Coin {
    float c = 1;               // cosine of the turn: the coin's height is |c| of its width
    float hop = 0;             // px up
    int face = 0;              // 0 heads, 1 tails (up now)
    bool flipping = false;
    int last = -1;             // the last result, -1 none
    std::string letter;        // "H" / "T" on the face
    std::string word;          // "HEADS" / "TAILS" (the last result), or "TAP TO FLIP"
    std::string hint;          // "OR SHAKE IT" before the first flip
    std::string heads, tails;  // "HEADS 3", "TAILS 2"
  } coin;
  struct Breathe {
    int size = 36;             // the box's side, px
    int phase = 0;             // 0 in, 1 hold, 2 out, 3 hold
    bool fresh = true, running = false, beep = true;
    std::string head;          // the phase ("BREATHE IN"...) or "TAP TO START"
    std::string sub;           // "BOX BREATHING 4-4-4-4" while fresh
    std::string seconds;       // "4" .. "1"
    std::string paused;        // "PAUSED" or ""
    std::string cycles;        // "CYCLES 2"
    std::string beep_line;     // "BEEP ON" / "BEEP OFF"
  } breathe;
  struct Score {
    int left = 0, right = 0;   // 0..99
    bool armed = false;        // the reset key waits for its second tap
    std::string key;           // "RESET" / "AGAIN?"
  } score;
  struct Lamp {
    uint32_t rgb = 0;          // 0xRRGGBB, the whole screen
    bool name_shown = false;
    bool dark_ink = false;     // the name in black (light colors), else white
    std::string name;
  } lamp;
};

// Each tool's view from its rules at now_ms (views.cpp); the level's from the sensor's raw tilt.
void levelView(const app::Level &level, const app::Tilt &raw, int64_t now_ms, ToolView &v);
void coinView(const app::Coin &coin, int64_t now_ms, ToolView &v);
void breatheView(const app::Breathe &breathe, ToolView &v);
void scoreView(const app::Score &score, int64_t now_ms, ToolView &v);
void lampView(const app::Lamp &lamp, int64_t now_ms, ToolView &v);

// Blackjack, "21" (batch 3d): the table, the side column and the dealer's bubble. Texts translated.
struct BlackjackView {
  enum class Stage : uint8_t { Start, Table, Over };
  Stage stage = Stage::Start;
  static constexpr int MAX_CARDS = 10, HANDS = 10;
  struct Card {
    int8_t rank = 0;           // 0 = 2 ... 8 = 10, 9 J, 10 Q, 11 K, 12 A
    int8_t suit = 0;           // 0 spades, 1 hearts, 2 diamonds, 3 clubs
    bool down = false;         // its back up (the dealer's hole card)
    bool shown = false;        // dealt (it may still be sliding in)
    float slide = 1;           // 0 at the shoe, 1 in its place
  };
  Card dealer[MAX_CARDS], player[MAX_CARDS];
  int n_dealer = 0, n_player = 0;
  std::string dealer_total, player_total;  // "17", soft "7/17"; empty before the first card lands
  bool dealer_total_hot = false, player_total_hot = false;  // 21 or over
  std::string result;          // the hand's result ("YOU WIN"), empty while it is played
  bool result_hot = false;
  int player_wins = 0, dealer_wins = 0;
  enum class Pip : uint8_t { Won, Lost, Push, Live, Later };
  Pip pips[HANDS] = {};
  std::string you, house;      // under the score
  bool one_button = true;      // between hands: one big button (main); in a hand HIT and STAND
  std::string main, hit, stand;
  bool buttons_on = false;     // the buttons take a press now
  bool stand_ring = false;     // one knock heard: STAND unless a second comes
  std::string bubble;          // the dealer's line, empty: no bubble
  static constexpr int POSES = 6;
  uint8_t pose = 0;            // 0 idle, 1 blink, 2 talk, 3 smug, 4 sad, 5 shock
  std::string title, hands;    // the start screen: "21", "10 HANDS"
  std::string match;           // the match result: "YOU WIN", "HOUSE WINS", "DRAW"
  bool match_hot = false;
};
// The table, cards and lines for the game at now_ms (views.cpp). Not const: asking the dealer's pose advances his blink.
void blackjackView(app::games::Blackjack &game, int64_t now_ms, BlackjackView &v);

// Fener Bekcisi, the lighthouse keeper (batch 3d): an LCD game, the same in every theme. Which LCD segments are lit,
// and the printed card over the glass on the title and pause screens. Texts translated.
struct FenerView {
  static constexpr int MAX_SEGS = 96;
  int segs = 0;               // segments in use (the art's count)
  bool lit[MAX_SEGS] = {};
  enum class Card : uint8_t { None, Title, Pause } card = Card::None;
  std::string game[2];        // title: "GAME A", "GAME B"
  std::string seas[2];        // title: "CALM SEAS", "BUSY SEAS"
  std::string click;          // title: "CLICK ON" / "CLICK OFF"
  std::string pause, resume, leave;  // pause card: "PAUSE", "TAP: CONTINUE", "SWIPE SIDEWAYS: MENU"
};
// The segments lit and the card shown for the game at now_ms (views.cpp).
void fenerView(const app::games::Fener &game, int64_t now_ms, FenerView &v);

// The endless runner (batch 3d): the world is a picture the game draws; over it the score, the best score, the new
// zone's name and the title or game-over panel. Texts translated and formatted.
struct RunnerView {
  std::string score, hi, zone;  // zone: empty when no banner shows
  enum class Panel : uint8_t { None, Ready, Dead } panel = Panel::None;
  std::string title, line1, line2;  // the panel's lines (Dead: line2 empty until a tap may retry)
  bool world_moved = false;         // the world picture changed since the last view
};
// The score, the best, the zone banner and the panel for the game at now_ms; world_moved as the caller knows it
// (views.cpp).
void runnerView(const app::games::Runner &game, int64_t now_ms, bool world_moved, RunnerView &v);

// The runner's world as its picture (ui/scenes/runner_world) draws it: the obstacles and the runner, in world cells
// (the rules: app/games/runner_sim.h, whose obstacle types these mirror).
struct RunnerWorld {
  enum Type : uint8_t { PUDDLE, CRATE, TALL, BIRD, BUG, ARCHER, BEAM, SWARM, PIT, HOPPER, WASP, LEDGE, ARROW, TYPES };
  static constexpr int MAX_OBS = 16;
  struct Ob {
    float x = 0, w = 0, y = 0, t = 0;  // world left edge, width, bottom height, seconds awake
    uint8_t type = 0, var = 0;         // ARCHER/ARROW var: 0 = head height, 1 = foot height
    bool alive = false, active = false, fired = false;
  };
  Ob obs[MAX_OBS];
  int zone = 0;                       // scenery, 0..3: meadow, desert, city, snow
  float dist = 0, view = 0;           // distance run, cells in sight
  float y = 0;                        // the runner's height
  bool on_ground = true, ducking = false;
  bool ready = false, dead = false;   // the title / the game-over screen
  float ledge_ht = 0, beam_hb = 0;    // a ledge's height, a beam's bottom
  float run_x0 = 0;                   // the runner's hit box starts this far from its origin
  float (*wasp_y)(float dxr) = nullptr;  // a wasp's height dxr cells ahead of the runner: its dive path
};
void runnerWorld(const app::games::Runner &game, RunnerWorld &w);

// The system pages (batch 3e): the board's status in a page header, device information, a text message, a short
// notice, the Wi-Fi setup steps. Texts translated.
struct StatusView {
  int batt_pct = 0;     // 0..100
  bool charging = false;
  int wifi_bars = 0;    // 0: offline, 1..3 by signal
};

struct InfoView {
  static constexpr int ROWS = 9;
  std::string title;           // "SYSTEM"
  StatusView status;
  std::string label[ROWS], value[ROWS];
  int left_rows = 0;           // rows in the left column; the rest go right
  int rows = 0;
  std::string hint;            // the controls, bottom line
};

struct MessageView {
  std::string title;           // empty: no header, the text takes the whole page
  StatusView status;           // shown with a title
  std::string text;            // fitted at the largest pitch that fits; '\n' breaks a line
  std::string hint;            // "TAP: BACK TO THE CLOCK"
};

struct NoticeView {
  std::string title, line;
};

struct SetupView {
  std::string title;           // "WI-FI SETUP"
  std::string steps[4];        // the four steps; steps[0] is followed by the network name
  std::string network;         // the setup access point's name, bright
  std::string footer;          // "IF NO PAGE OPENS, GO TO 192.168.4.1"
  std::string qr;              // the QR payload (join the network)
};

// The radio page's text inputs (the visualizer's levels are filled by the caller). The playback state mirrors
// RadioState (app/radio/Radio.h).
struct RadioIn {
  enum class Play : uint8_t { Off, Connecting, Playing, Failed } play = Play::Off;
  int station = 0, station_count = 1, group = 0, groups = 0;  // groups: at most RadioView::GROUPS
  std::string station_name, group_name, title;  // title: the stream's, may be empty
  std::string group_keys[RadioView::GROUPS];
  std::string time;  // "HH:MM"
  int volume = -1;   // while it changes, else -1
};
void radioView(const RadioIn &in, int64_t now_ms, RadioView &v);

// The settings page (batch 3e): the item list's window on the left; on the right the chosen item's value between two
// tap zones, or a few lines (help, Wi-Fi, about) with an optional QR code. Texts translated.
struct SettingsView {
  static constexpr int ROWS = 5;
  std::string rows[ROWS];  // the items shown, from top
  int top = 0, sel = 0, count = 0;  // the first shown, the selected one, how many items
  enum class Panel : uint8_t { Value, Lines } panel = Panel::Value;
  // Value: what the item sets, the value, a note under it (or a brightness meter, 0..100; -1: none)
  std::string what, value, note;
  enum class NoteInk : uint8_t { Dim, Lit, Hot } note_ink = NoteInk::Dim;
  int meter = -1;
  // Lines: a title, a corner text (help page n/m), four lines (the first bright when it is the answer), a QR code
  std::string title, corner, lines[4];
  bool first_lit = false;
  std::string qr;
};

}  // namespace model
