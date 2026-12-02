#pragma once

// Wi-Fi station on ESP-IDF's esp_wifi/esp_netif. The network is kept by the Wi-Fi driver in NVS (nvs.net80211), where
// Arduino's WiFi kept it too, so a board updated from older firmware joins the same network. After a lost connection
// it joins again at once; a join that fails is retried by the caller (Net_Loop, every 30 s).

#include <string>
#include <vector>

enum class WifiState { Off, Idle, Connecting, Connected, Failed };  // Failed: the network refused us (password)

void Wifi_Begin(const char *hostname);
// Joins this network and saves it (pass may be empty for an open network).
void Wifi_Connect(const std::string &ssid, const std::string &pass);
// Joins the saved network again; false when none is saved.
bool Wifi_Reconnect();
// Leaves the network; forget = also erase the saved one.
void Wifi_Disconnect(bool forget);
// Radio off (night sleep) and back on; Wifi_Start joins the saved network.
void Wifi_Stop();
void Wifi_Start();

WifiState Wifi_State();
bool Wifi_Connected();
bool Wifi_HasSaved();
std::string Wifi_SavedSsid();
std::string Wifi_SavedPass();
std::string Wifi_Ssid();  // of the network we are on, "" when not connected
std::string Wifi_Ip();    // "0.0.0.0" when not connected
int Wifi_Rssi();     // dBm, 0 when not connected

// Access point for the setup portal (open, 192.168.4.1), next to the station; off again with Wifi_ApStop.
void Wifi_ApStart(const char *ssid);
void Wifi_ApStop();

struct WifiNet {
  std::string ssid;
  int rssi;
  bool open;
};
// A scan in the background; Wifi_ScanResults is false while it runs, then gives the networks (strongest first, each
// name once) and ends the scan.
bool Wifi_ScanStart();
bool Wifi_ScanResults(std::vector<WifiNet> &out);
