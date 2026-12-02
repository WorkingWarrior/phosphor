#include "Portal.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "Wifi.h"
#include <esp_http_server.h>
#include <esp_netif.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <lwip/sockets.h>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <mutex>

static httpd_handle_t server = nullptr;
static TaskHandle_t dns_task = nullptr;
static volatile bool dns_run = false;
static const char *TAG = "portal";
static std::string device_name;

static std::mutex saved_lock;  // the form: written by the web server's task, taken by the main loop
static bool saved = false;
static std::string saved_ssid, saved_pass, saved_name;

static std::vector<WifiNet> nets;  // the last scan, for the form (web server's task only)

// ---- DNS: every A question gets 192.168.4.1 --------------------------------------------------------------------

static void dnsTask(void *)
{
  int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  sockaddr_in addr = {};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(53);
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  timeval tv = { 1, 0 };  // wakes every second to see whether to stop
  if (s < 0 || bind(s, (sockaddr *)&addr, sizeof(addr)) < 0 || setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0) {
    ESP_LOGW(TAG, "no DNS server");
    dns_run = false;
  }
  uint8_t buf[512];
  while (dns_run) {
    sockaddr_in from;
    socklen_t from_len = sizeof(from);
    int n = recvfrom(s, buf, sizeof(buf) - 16, 0, (sockaddr *)&from, &from_len);
    // A plain query (QR=0, opcode 0) with exactly one question.
    if (n < 12 || (buf[2] & 0xF8) != 0 || buf[4] != 0 || buf[5] != 1) continue;
    int i = 12;
    while (i < n && buf[i] != 0) {
      if (buf[i] & 0xC0) break;  // a pointer cannot appear in a question
      i += buf[i] + 1;
    }
    if (i >= n || buf[i] != 0 || i + 5 > n) continue;
    i += 5;  // the root label, type, class
    bool a_in = buf[i - 4] == 0 && buf[i - 3] == 1 && buf[i - 2] == 0 && buf[i - 1] == 1;
    buf[2] = 0x84 | (buf[2] & 0x01);  // response, authoritative, keep RD
    buf[3] = 0x00;                    // no error
    buf[6] = 0;
    buf[7] = a_in ? 1 : 0;  // other types: an empty answer
    memset(buf + 8, 0, 4);  // no authority or additional records
    if (a_in) {
      const uint8_t answer[16] = { 0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 192, 168, 4, 1 };
      memcpy(buf + i, answer, sizeof(answer));
      i += sizeof(answer);
    }
    sendto(s, buf, i, 0, (sockaddr *)&from, from_len);
  }
  if (s >= 0) close(s);
  dns_task = nullptr;
  vTaskDelete(nullptr);
}

// ---- web pages --------------------------------------------------------------------------------------------------

static std::string esc(const std::string &in)
{
  std::string out;
  out.reserve(in.size());
  for (char c : in) {
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&#39;"; break;
      default: out += c;
    }
  }
  return out;
}

static std::string urlDecode(const char *in)
{
  std::string out;
  for (const char *p = in; *p; p++) {
    if (*p == '+') {
      out += ' ';
    } else if (*p == '%' && std::isxdigit((unsigned char)p[1]) && std::isxdigit((unsigned char)p[2])) {
      char hex[3] = { p[1], p[2], 0 };
      out += (char)std::strtol(hex, nullptr, 16);
      p += 2;
    } else {
      out += *p;
    }
  }
  return out;
}

static const char HEAD[] =
  "<!DOCTYPE html><html><head><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
  "<title>Phosphor setup</title><style>body{font-family:sans-serif;max-width:420px;margin:24px auto;padding:0 16px}"
  "input,button,a.b{display:block;box-sizing:border-box;width:100%;font-size:17px;padding:10px;margin:6px 0 14px}"
  "a.b,button{background:#1976d2;color:#fff;border:0;border-radius:6px;text-align:center;text-decoration:none}"
  "label{font-size:14px;color:#444}</style></head><body><h2>Phosphor setup</h2>";
static const char TAIL[] = "</body></html>";

static esp_err_t sendPage(httpd_req_t *req, const std::string &body)
{
  httpd_resp_set_type(req, "text/html");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  std::string page = HEAD + body + TAIL;
  return httpd_resp_send(req, page.c_str(), page.size());
}

static esp_err_t rootPage(httpd_req_t *req)
{
  return sendPage(req, "<a class=b href=/wifi>Configure WiFi</a>");
}

static esp_err_t wifiPage(httpd_req_t *req)
{
  std::vector<WifiNet> fresh;
  if (nets.empty()) {  // the first visit: wait for the scan started with the portal
    for (int i = 0; i < 60 && !Wifi_ScanResults(fresh); i++) vTaskDelay(pdMS_TO_TICKS(100));
    nets = fresh;
  } else if (Wifi_ScanResults(fresh)) {
    nets = fresh;
  }
  Wifi_ScanStart();  // newer results for the next visit

  std::string body = "<form method=post action=/wifisave><label>Network</label><input name=s list=nets autocomplete=off "
                "autocapitalize=none required maxlength=32><datalist id=nets>";
  for (const auto &n : nets) {
    body += "<option value=\"" + esc(n.ssid) + "\">" + esc(n.ssid) + " (" + std::to_string(n.rssi) + " dBm" + (n.open ? ", open" : "") +
            ")</option>";
  }
  body += "</datalist><label>Password</label><input name=p type=password maxlength=64>"
          "<label>Device name (e.g. desk)</label><input name=n maxlength=31 value=\"";
  body += esc(device_name) + "\"><button type=submit>Save</button></form>";
  return sendPage(req, body);
}

// The whole form has to arrive within this long: the setup network is open, and a client that sends a byte now and
// then must not hold the web server's only task (and Portal_Stop, which waits for it) for ever.
#define FORM_DEADLINE_US (15 * 1000000LL)

static esp_err_t savePage(httpd_req_t *req)
{
  char body[512];  // the longest valid form, every character %XX-encoded, is 389 bytes
  int len = req->content_len;
  if (len <= 0 || len >= (int)sizeof(body)) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad form");
  int64_t deadline = esp_timer_get_time() + FORM_DEADLINE_US;
  for (int got = 0; got < len;) {
    if (esp_timer_get_time() > deadline) return ESP_FAIL;
    int n = httpd_req_recv(req, body + got, len - got);
    if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
    if (n <= 0) return ESP_FAIL;
    got += n;
  }
  body[len] = 0;
  char s[100] = "", p[200] = "", n[100] = "";  // encoded: up to 3 bytes per character
  // A value too long for its buffer comes back empty (ESP_ERR_HTTPD_RESULT_TRUNC): refuse it rather than save, say,
  // an empty password. A missing field (ESP_ERR_NOT_FOUND) stays empty.
  auto fits = [&](const char *key, char *buf, size_t size) {
    return httpd_query_key_value(body, key, buf, size) != ESP_ERR_HTTPD_RESULT_TRUNC;
  };
  if (!fits("s", s, sizeof(s)) || !fits("p", p, sizeof(p)) || !fits("n", n, sizeof(n)))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "field too long");
  std::string ssid = urlDecode(s);
  if (ssid.empty() || ssid.size() > 32) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "no network name");
  std::string pass = urlDecode(p);
  if (pass.size() > 64) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "password too long");
  {
    std::lock_guard<std::mutex> g(saved_lock);
    saved_ssid = ssid;
    saved_pass = pass;
    saved_name = urlDecode(n);
    saved = true;
  }
  return sendPage(req, "<p>Saved. Phosphor is joining <b>" + esc(ssid) +
                         "</b> now.</p><p>If the screen still shows the setup page after a minute, join this network "
                         "again and check the password.</p>");
}

// Anything else, captive-portal checks included (/generate_204, /hotspot-detect.html, ...): to the start page.
static esp_err_t redirect(httpd_req_t *req)
{
  httpd_resp_set_status(req, "302 Found");
  httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
  return httpd_resp_send(req, nullptr, 0);
}

// ---- start and stop ---------------------------------------------------------------------------------------------

void Portal_Start(const char *ap_ssid, const std::string &name)
{
  device_name = name;
  nets.clear();
  Wifi_ApStart(ap_ssid);

  // The DHCP server hands out 192.168.4.1 as the DNS server.
  esp_netif_t *ap = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
  if (ap) {
    esp_netif_dns_info_t dns = {};
    dns.ip.type = ESP_IPADDR_TYPE_V4;
    dns.ip.u_addr.ip4.addr = ESP_IP4TOADDR(192, 168, 4, 1);
    uint8_t offer = 0x02;  // OFFER_DNS
    esp_netif_dhcps_stop(ap);
    esp_netif_dhcps_option(ap, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer, sizeof(offer));
    esp_netif_set_dns_info(ap, ESP_NETIF_DNS_MAIN, &dns);
    esp_netif_dhcps_start(ap);
  }
  Wifi_ScanStart();

  dns_run = true;
  xTaskCreate(dnsTask, "portal_dns", 3072, nullptr, 5, &dns_task);

  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.uri_match_fn = httpd_uri_match_wildcard;
  cfg.stack_size = 6144;
  cfg.lru_purge_enable = true;  // phones open many connections to the captive checks
  if (httpd_start(&server, &cfg) != ESP_OK) {
    ESP_LOGW(TAG, "web server did not start");
    server = nullptr;
    return;
  }
  const httpd_uri_t uris[] = {
    { "/", HTTP_GET, rootPage, nullptr },
    { "/wifi", HTTP_GET, wifiPage, nullptr },
    { "/wifisave", HTTP_POST, savePage, nullptr },
    { "/*", HTTP_GET, redirect, nullptr },
  };
  for (const auto &u : uris) httpd_register_uri_handler(server, &u);
  ESP_LOGI(TAG, "%s on 192.168.4.1", ap_ssid);
}

void Portal_Stop()
{
  if (server) httpd_stop(server);
  server = nullptr;
  dns_run = false;
  while (dns_task) vTaskDelay(pdMS_TO_TICKS(50));  // the socket is closed before port 53 or the AP goes away
  Wifi_ApStop();
  nets.clear();
}

bool Portal_Saved(std::string &ssid, std::string &pass, std::string &name)
{
  std::lock_guard<std::mutex> g(saved_lock);
  if (!saved) return false;
  saved = false;
  ssid = saved_ssid;
  pass = saved_pass;
  name = saved_name;
  return true;
}
