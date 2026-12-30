#pragma once

// The two buttons on the back, as events and what they ask for. Buttons and buttonResponse have no hardware
// (host-tested); app::keys below samples the pins every loop round and acts on the response. Runs in the UI task.
//
// PWR: tap = screen off/on, hold 3 s = power off. BOOT: tap = next brightness level (or wake), hold 5 s = Wi-Fi reset.
// A tap counts on release, so a hold never also counts as a tap; a hold acts as soon as it is long enough. Either tap
// first stops a ringing alarm and then does nothing else (PWR still turns a dark screen on). A PWR press still down from
// switching the board on (or one a cut-off or a wake already used) is ignored until it is let go.
#include <stdint.h>

namespace app {

class Buttons {
 public:
  static constexpr int DEBOUNCE_MS = 30;     // a shorter press is no tap
  static constexpr int PWR_HOLD_MS = 3000;   // power off
  static constexpr int BOOT_HOLD_MS = 5000;  // Wi-Fi reset

  enum Event : unsigned { None = 0, PwrTap = 1, PwrHold = 2, BootTap = 4, BootHold = 8 };

  // One sample of both buttons (true = pressed). The events it completes, as a mask: at most one per button.
  unsigned sample(bool pwr, bool boot, int64_t now_ms);
  // PWR is to be ignored until released (pressed: it is down now); a press being timed is dropped.
  void rearmPwr(bool pressed);
  // BOOT is down and already used (it woke the board): its release is no tap.
  void bootUsed(int64_t now_ms);
  // A press is being timed (night sleep waits for its end).
  bool down() const { return pwr_down_ms_ || boot_down_ms_; }

 private:
  int64_t pwr_down_ms_ = 0;
  int64_t boot_down_ms_ = 0;
  bool pwr_held_ = false;  // the hold already acted: the release is no tap
  bool boot_held_ = false;
  bool pwr_armed_ = false;
};

enum class ButtonResponse { None, ScreenOn, ScreenOff, StepBrightness, PowerOff, WifiReset };

// What one event asks for. stopped_alarm: the tap stopped a ringing alarm (ask only for a tap, it has that effect).
ButtonResponse buttonResponse(Buttons::Event e, bool stopped_alarm, bool display_on);

// The board's two buttons on the device (hal/buttons.h): sampled every loop round, their responses acted on. The page
// and the Wi-Fi reset's notice are the host's. buttons.cpp, on the device only.
namespace keys {

struct Host {
  bool (*tap_used)();     // a tap: the page takes it first (it stops a ringing alarm); true: it did
  void (*wifi_reset)();   // a notice, then forget the network and open the setup portal
};

void begin(const Host &host);  // after hal::buttons: a PWR press still down from switching on is no tap
void poll(int64_t now_ms);
Buttons &state();               // the night sleep and its wake-up reach the press being timed here

}  // namespace keys

}  // namespace app
