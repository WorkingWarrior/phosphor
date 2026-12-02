#pragma once

#include <stdint.h>
#include <string>

// Connects to saved Wi-Fi or opens the setup portal, then starts mDNS, NTP and the HTTP API.
void Net_Begin(bool force_portal);
void Net_Loop();
// Wi-Fi off for a night sleep (true) and back on (false); Net_Loop must not run in between.
void Net_Sleep(bool asleep);
bool Net_Connected();
std::string Net_Ip();
int Net_Rssi();
// Forgets Wi-Fi credentials and restarts into the setup portal.
void Net_ResetWifi();
// POSIX TZ string, e.g. "<+03>-3"; kept in NVS for the next boot, the RTC is resynced.
void Net_SetTimezone(const char *posix_tz);
