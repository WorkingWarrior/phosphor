#pragma once

// Waveshare ESP32-S3-Touch-LCD-3.49: 3.49" 172x640 IPS bar, AXS15231B over QSPI with capacitive touch on the same chip,
// PWM backlight, PCF85063 RTC, battery ADC on GPIO4, TCA9554 expander (EXIO6 = battery power latch), BOOT button on GPIO0.
// Mounted as a landscape strip: the firmware works in 640x172 and the driver rotates into the native portrait
// panel. Frames are RGB565 little endian, row major.
//
// The bar runs as the retro desk gadget (model/pages.cpp): swipe left/right = page, swipe up/down = volume, taps act on
// the page. The two buttons on the back are the board's own: PWR (GPIO16) tap = screen off/on, hold 3 s = power off on
// battery; BOOT (GPIO0) tap = next brightness step, hold 5 s = Wi-Fi reset; RESET restarts. Either button first stops a
// ringing alarm. Touch never resets Wi-Fi: a palm resting on the glass must not wipe the setup.

#include "../../src/app/buttons.h"
#include "../../src/app/display_policy.h"
#include "../../src/app/power.h"
#include "../../src/app/settings/Settings.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "../../src/core/Board.h"
#include "../../src/hal/i2c_bsp.h"
#include "../../src/app/NightPolicy.h"
#include "../../src/core/Board.h"
#include "../../src/hal/i2c_bsp.h"
#include "../../src/model/ui_model.h"
#include "../../src/ui/runtime/gesture.h"
#include "../../src/ui/fx/crt_transition.h"
#include <algorithm>
#include <string>

using model::Page;  // the page vocabulary (model/ui_model.h)

// Blends two RGB565 colors: w = 0 gives a, 256 gives b.
static inline uint16_t mix565(uint16_t a, uint16_t b, int w)
{
  int r = (a >> 11) + ((((b >> 11) - (a >> 11)) * w) >> 8);
  int g = ((a >> 5) & 63) + (((((b >> 5) & 63) - ((a >> 5) & 63)) * w) >> 8);
  int bl = (a & 31) + ((((b & 31) - (a & 31)) * w) >> 8);
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

class Touch349Board : public Board, private app::PowerHost {
 public:
  static constexpr int WIDTH = 640;
  static constexpr int HEIGHT = 172;
  // BOOT steps through these (app/display_policy.h); the overlay lights one segment per step.
  static constexpr const int *LEVELS = app::DisplayPolicy::LEVELS;
  static constexpr int LEVEL_COUNT = app::DisplayPolicy::LEVEL_COUNT;
  // Bar palette from DESIGN.md (OKLCH converted), RGB565.
  static constexpr uint16_t BG = 0x1081;
  static constexpr uint16_t INK = 0xF77C;

  Touch349Board();

  const char *model() const override { return "waveshare-touch-lcd-3.49"; }
  void begin() override;

  int width() const override { return WIDTH; }
  int height() const override { return HEIGHT; }
  const char *frameFormat() const override { return "rgb565"; }
  size_t frameBytes() const override { return (size_t)WIDTH * HEIGHT * 2; }
  bool acceptFrame(const uint8_t *buf, size_t len, uint8_t *out) const override;

  void render(const DateTime &now);
  void showSetup(const char *ap_name);
  void showNotice(const char *title, const char *line);

  DateTime now() override;
  void setTime(const DateTime &t) override;
  Sensors readSensors() override;
  int ownSpeakerVolume() const override;
  void setOwnSpeakerVolume(int pct) override;
  void ownSpeakerBeep(int hz, int ms) override;
  void setBrightness(int pct, bool show_level = true) override;
  int brightness() const override { return light_.brightness(); }
  void setDim(int pct) override;
  int dimLevel() const override { return light_.dim(); }
  void setDisplayOn(bool on) override;
  int displayOn() const override { return display_on_ ? 1 : 0; }
  bool snapshot(uint8_t *out);
  void tick(const DateTime &now);
  uint32_t frameIntervalMs() const { return display_on_ ? model::pages::frameMs(model::nav().page) : 0; }
  uint32_t idleMs();
  void sleepIfDue();
  // "battsim" (Touch349Power.cpp) is the board's own; everything else is the gadget's.
  std::string command(const std::string &name, const std::string &arg);
  const char *settingsPage() const override { return SETTINGS_PAGE; }
  std::string settingsText() { return settings::text(); }
  bool applySettings(const std::string &body, std::string &err) { return settings::apply(body, err); }
  const char *boardRevision() const override { return rev_info_; }
  std::string statusExtra() const override;

 private:
  void initPanel();
  // The screen's touch events (ui/runtime): into gestures for the gadget and the apps' touch sinks.
  void touchDown(int x, int y, int64_t ms);
  void touchMove(int x, int y, int64_t ms);
  void touchUp();
  // /cmd touch "kind,x,y": queued into the same input path as a finger (ui::touchInject).
  std::string injectTouch(const std::string &arg);
  void checkButtons(int64_t now_ms);
  void pollInput();
  void stepBrightness();
  // app::PowerHost (Touch349Power.cpp): what the power manager asks of the board (and now(), above).
  bool displayIsOn() const override { return display_on_; }
  void displayOffNow() override;
  void notice(const char *title, const char *line) override;
  NightInputs nightInputs(const DateTime &t) override;
  void sensorsSleep(bool asleep) override;
  void clockStale() override;
  void wokeByHand() override;
  void pwrUsed() override;
  // Shows a finished picture: adds the brightness overlay while it is up, unfolds it after power-on, stays dark while
  // the screen is off.
  void show(const uint16_t *landscape);
  // Power off/on transitions (an old CRT: the picture squeezes into a line, the line into a dot; ui/fx/crt_transition).
  // Off runs from the loop a frame at a time (pumpTransition); finishDisplayOff plays the rest at once.
  void pumpTransition(int64_t now_ms);
  void finishDisplayOff();
  void unfold(const uint16_t *to);
  // Shows, updates or hides the overlays to match the board's state, in the current theme (Touch349Ui.cpp).
  void syncOverlays(bool native);
  // Draws the page as a native screen when it has one (Touch349Ui.cpp); false: draw it the old way.
  bool renderNative(const DateTime &now);
  // Shows the native screen just built and sends it to the panel now (Touch349Ui.cpp).
  void presentNative(bool overlays);
  void pushAnimFrame(ui::fx::crt::Kind kind, int i, const uint16_t *picture);  // a transition frame to the panel
  // Sends the Degraded page drawn into the canvas.
  void pushCanvas() { show(canvas_); }

  I2cMasterBus i2c_;        // RTC, TCA9554
  I2cMasterBus touch_i2c_;  // AXS15231B touch
  bool v2_ = false;
  char rev_info_[24] = "";
  uint16_t *canvas_ = nullptr;  // pages drawn on the board, PSRAM
  uint16_t *anim_ = nullptr;    // transition frames, PSRAM
  uint16_t *anim_src_ = nullptr;  // the picture that collapses: a copy, as the UI renders on meanwhile (PSRAM)
  int crt_frame_ = -1;            // the next collapse frame, -1: none running
  int64_t crt_next_ms_ = 0;       // when it is due
  int64_t off_at_ms_ = 0;         // the light has faded out by then: the backlight supply goes off
  static constexpr int OFF_FADE_MS = 100;

  app::DisplayPolicy light_;  // saved brightness (NVS rlcd/bright), temporary dimming, BOOT steps
  int lightPct() const { return light_.applied(); }

  bool display_on_ = true;
  bool unfold_next_ = true;      // the next picture comes in with the power-on transition (also at boot)
  int64_t level_until_ms_ = 0;  // brightness overlay on screen until then

  app::Buttons buttons_;  // PWR and BOOT: taps and holds (app/buttons.h)

  int64_t last_input_ms_ = 0;  // last touch or button press (night sleep waits for a quiet minute)
  int64_t last_poll_ms_ = 0;
  bool touch_irq_ = false;     // V2: touch reads follow the expander interrupt (touchWanted)
  bool touching_ = false;
  bool swallow_touch_ = false;  // this touch woke the screen (or the board): its release is no gesture
  gesture::Tracker gesture_;

  app::Power power_;  // night sleep, low-battery cut-off, power log (app/power.h)
};

// The board this firmware is built for, with the members only the composition root uses (drawing, the page loop, /cmd,
// the settings text); core/ and app/ reach the rest through board() (core/Board.h). Defined in main/main.cpp.
Touch349Board &touch349();
