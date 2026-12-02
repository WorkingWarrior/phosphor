#include "HttpGet.h"
#include <esp_http_client.h>
#include <esp_crt_bundle.h>

int Http_Get(const char *url, std::string &body, int timeout_ms, size_t max_len)
{
  body.clear();
  esp_http_client_config_t cfg = {};
  cfg.url = url;
  cfg.timeout_ms = timeout_ms;
  cfg.crt_bundle_attach = esp_crt_bundle_attach;
  esp_http_client_handle_t c = esp_http_client_init(&cfg);
  if (!c) return -ESP_ERR_NO_MEM;

  int code;
  esp_err_t err = esp_http_client_open(c, 0);
  if (err != ESP_OK) {
    code = -err;
  } else if (esp_http_client_fetch_headers(c) < 0) {
    code = -ESP_FAIL;
  } else {
    code = esp_http_client_get_status_code(c);
    if (code == 200) {
      char buf[512];
      int n;
      while ((n = esp_http_client_read(c, buf, sizeof(buf))) > 0) {
        if (body.size() + n > max_len) {
          code = -1;
          break;
        }
        body.append(buf, n);
      }
      if (n < 0) code = -ESP_FAIL;  // the connection broke mid-body
    }
  }
  esp_http_client_close(c);
  esp_http_client_cleanup(c);
  if (code != 200) body.clear();
  return code;
}
