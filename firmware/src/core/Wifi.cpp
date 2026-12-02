#include "Wifi.h"
#include <stdio.h>
#include <esp_wifi.h>
#include <esp_netif.h>
#include <esp_event.h>
#include <esp_err.h>
#include <algorithm>
#include <cstring>
#include <atomic>

static esp_netif_t *sta_netif = nullptr, *ap_netif = nullptr;
static std::atomic<WifiState> state_{ WifiState::Off };
static std::atomic<bool> had_ip{ false };  // got an address since the last join started: a later drop is a lost connection
static std::atomic<bool> scan_running{ false }, scan_done{ false };

// The Wi-Fi driver's event task: no printing, no waiting.
static void onEvent(void *, esp_event_base_t base, int32_t id, void *data)
{
  if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    had_ip = true;
    state_ = WifiState::Connected;
    return;
  }
  if (base != WIFI_EVENT) return;
  if (id == WIFI_EVENT_SCAN_DONE) {
    scan_done = true;
  } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
    uint8_t reason = static_cast<wifi_event_sta_disconnected_t *>(data)->reason;
    bool lost = had_ip.exchange(false);
    if (state_ == WifiState::Off || reason == WIFI_REASON_ASSOC_LEAVE) {  // we left (new network, reset, sleep)
      if (state_ == WifiState::Connected) state_ = WifiState::Idle;
    } else if (lost) {
      state_ = WifiState::Connecting;  // the network went away under us: join again at once
      esp_wifi_connect();
    } else {
      bool refused = reason == WIFI_REASON_AUTH_FAIL || reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
                     reason == WIFI_REASON_HANDSHAKE_TIMEOUT || reason == WIFI_REASON_AUTH_EXPIRE ||
                     reason == WIFI_REASON_802_1X_AUTH_FAILED;
      state_ = refused ? WifiState::Failed : WifiState::Idle;
    }
  }
}

void Wifi_Begin(const char *hostname)
{
  // The errors are logged (file, line, call); the firmware runs on without Wi-Fi rather than reboot in a loop.
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_init());
  esp_event_loop_create_default();  // ESP_ERR_INVALID_STATE when it exists already: fine
  sta_netif = esp_netif_create_default_wifi_sta();
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_netif_set_hostname(sta_netif, hostname));
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_init(&cfg));
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onEvent, nullptr));
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onEvent, nullptr));
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_mode(WIFI_MODE_STA));
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_start());
  state_ = WifiState::Idle;
}

// Every access point of the network, strongest first (a mesh or a repeater has several under one name).
static void joinSettings(wifi_config_t &c, bool has_pass)
{
  c.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
  c.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
  c.sta.threshold.authmode = has_pass ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
  c.sta.pmf_cfg.capable = true;
}

static void join()
{
  had_ip = false;
  state_ = WifiState::Connecting;
  if (esp_wifi_connect() != ESP_OK) state_ = WifiState::Idle;  // radio off (night sleep): no event would end the join
}

// The driver's ssid[32] and password[64] hold a value of the full length with no NUL after it (a 32-character SSID,
// a 64-digit hex key); a shorter one ends with a NUL.
static void putField(uint8_t *dst, size_t cap, const std::string &v) { memcpy(dst, v.data(), std::min(v.size(), cap)); }
static std::string getField(const uint8_t *src, size_t cap)
{
  const char *p = reinterpret_cast<const char *>(src);
  return std::string(p, strnlen(p, cap));
}

void Wifi_Connect(const std::string &ssid, const std::string &pass)
{
  esp_wifi_disconnect();
  wifi_config_t c = {};
  putField(c.sta.ssid, sizeof(c.sta.ssid), ssid);  // c is zeroed: a shorter value keeps its NUL
  putField(c.sta.password, sizeof(c.sta.password), pass);
  joinSettings(c, !pass.empty());
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_config(WIFI_IF_STA, &c));  // saved in NVS by the driver
  join();
}

bool Wifi_Reconnect()
{
  wifi_config_t c = {};
  if (esp_wifi_get_config(WIFI_IF_STA, &c) != ESP_OK || !c.sta.ssid[0]) return false;
  wifi_config_t want = c;
  joinSettings(want, c.sta.password[0] != 0);
  esp_wifi_disconnect();
  if (memcmp(&want, &c, sizeof(c)) != 0) ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_config(WIFI_IF_STA, &want));  // once, for a network saved by older firmware
  join();
  return true;
}

void Wifi_Disconnect(bool forget)
{
  state_ = WifiState::Idle;
  had_ip = false;
  esp_wifi_disconnect();
  if (forget) {
    wifi_config_t c = {};
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_config(WIFI_IF_STA, &c));
  }
}

void Wifi_Stop()
{
  state_ = WifiState::Off;
  had_ip = false;
  esp_wifi_disconnect();
  esp_wifi_stop();
}

void Wifi_Start()
{
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_start());
  state_ = WifiState::Idle;
  Wifi_Reconnect();
}

WifiState Wifi_State() { return state_; }
bool Wifi_Connected() { return state_ == WifiState::Connected; }

static wifi_config_t savedConfig()
{
  wifi_config_t c = {};
  esp_wifi_get_config(WIFI_IF_STA, &c);
  return c;
}
bool Wifi_HasSaved() { return savedConfig().sta.ssid[0] != 0; }
std::string Wifi_SavedSsid() { return getField(savedConfig().sta.ssid, sizeof(wifi_sta_config_t::ssid)); }
std::string Wifi_SavedPass() { return getField(savedConfig().sta.password, sizeof(wifi_sta_config_t::password)); }

std::string Wifi_Ssid()
{
  wifi_ap_record_t ap;
  if (!Wifi_Connected() || esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return "";
  return reinterpret_cast<const char *>(ap.ssid);
}

std::string Wifi_Ip()
{
  esp_netif_ip_info_t ip = {};
  if (sta_netif && Wifi_Connected()) esp_netif_get_ip_info(sta_netif, &ip);
  char text[16];
  snprintf(text, sizeof(text), IPSTR, IP2STR(&ip.ip));
  return text;
}

int Wifi_Rssi()
{
  wifi_ap_record_t ap;
  return Wifi_Connected() && esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : 0;
}

void Wifi_ApStart(const char *ssid)
{
  if (!ap_netif) ap_netif = esp_netif_create_default_wifi_ap();  // 192.168.4.1 with a DHCP server
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_mode(WIFI_MODE_APSTA));
  wifi_config_t c = {};
  strlcpy(reinterpret_cast<char *>(c.ap.ssid), ssid, sizeof(c.ap.ssid));
  c.ap.ssid_len = strlen(reinterpret_cast<char *>(c.ap.ssid));
  c.ap.authmode = WIFI_AUTH_OPEN;
  c.ap.max_connection = 4;
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_config(WIFI_IF_AP, &c));
}

void Wifi_ApStop()
{
  ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_set_mode(WIFI_MODE_STA));
}

bool Wifi_ScanStart()
{
  if (scan_running) return true;
  scan_done = false;
  if (esp_wifi_scan_start(nullptr, false) != ESP_OK) return false;
  scan_running = true;
  return true;
}

bool Wifi_ScanResults(std::vector<WifiNet> &out)
{
  out.clear();
  if (scan_running && !scan_done) return false;
  scan_running = false;
  uint16_t n = 0;
  esp_wifi_scan_get_ap_num(&n);
  n = std::min<uint16_t>(n, 40);
  std::vector<wifi_ap_record_t> rec(n);
  if (n && esp_wifi_scan_get_ap_records(&n, rec.data()) != ESP_OK) n = 0;
  rec.resize(n);
  esp_wifi_clear_ap_list();
  std::sort(rec.begin(), rec.end(), [](const wifi_ap_record_t &a, const wifi_ap_record_t &b) { return a.rssi > b.rssi; });
  for (const auto &r : rec) {
    std::string ssid(reinterpret_cast<const char *>(r.ssid));
    if (ssid.empty() || std::any_of(out.begin(), out.end(), [&](const WifiNet &w) { return w.ssid == ssid; })) continue;
    out.push_back({ ssid, r.rssi, r.authmode == WIFI_AUTH_OPEN });
  }
  return true;
}
