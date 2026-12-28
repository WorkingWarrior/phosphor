#pragma once

#include <stdint.h>
#include <string>

// What the network layer shows, done by the UI's owner (main.cpp); net.cpp does not touch the page state or the display
// (03-migration-roadmap.md stage 4). Every hook runs in the main loop's task.
struct NetUi {
  void (*named)(const char *name);                     // the device name (NVS, or the default), before anything else
  void (*setup)(const char *ap_name);                  // the Wi-Fi setup page, while the portal is open
  void (*notice)(const char *title, const char *line);  // a notice, up until redraw
  void (*redraw)();                                     // the page again
};

// Connects to saved Wi-Fi or opens the setup portal, then starts mDNS, NTP and the HTTP API.
void Net_Begin(bool force_portal, const NetUi &ui);
void Net_Loop();
// An update notice is on screen and the loop must not render pages over it (see net.cpp).
bool Net_NoticeHeld();
// Wi-Fi off for a night sleep (true) and back on (false); Net_Loop must not run in between.
void Net_Sleep(bool asleep);
bool Net_Connected();
std::string Net_Ip();
int Net_Rssi();
// Forgets Wi-Fi credentials and restarts into the setup portal.
void Net_ResetWifi();
// POSIX TZ string, e.g. "<+03>-3"; kept in NVS for the next boot, the RTC is resynced.
void Net_SetTimezone(const char *posix_tz);
// Corrects the RTC when the daylight saving offset changed while it could not be told (Wi-Fi off for the night). Reads the
// RTC only, no Wi-Fi; cheap, safe to call often. Does nothing unless the offset the RTC was written under is known.
void Net_ZoneCheck();
// The RTC was set from something other than NTP, so the offset it holds is unknown: ZoneCheck stays idle until the next NTP sync.
void Net_ForgetRtcZone();
