#ifdef BOARD_TOUCH349

#include "RadioStream.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <freertos/stream_buffer.h>
#include <esp_http_client.h>
#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <algorithm>
#include <atomic>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const char *TAG = "radio_net";

#define RING_BYTES (64 * 1024)
#define READ_CHUNK 2048
#define MAX_REDIRECTS 5

static StreamBufferHandle_t ring = nullptr;
static StaticStreamBuffer_t ring_struct;
static TaskHandle_t task = nullptr;
static SemaphoreHandle_t url_mx = nullptr;
static char url_next[256] = "";
static std::atomic<uint32_t> want_gen{ 0 };
static std::atomic<uint32_t> buf_gen{ 0 };
static std::atomic<uint8_t> buf_codec{ (uint8_t)RadioCodec::None };
static void (*title_cb)(const char *) = nullptr;

// filled by the HTTP event handler from the response headers
static int meta_int = 0;
static RadioCodec hdr_codec = RadioCodec::None;

static esp_err_t onEvent(esp_http_client_event_t *e)
{
  if (e->event_id != HTTP_EVENT_ON_HEADER) return ESP_OK;
  if (strcasecmp(e->header_key, "icy-metaint") == 0) {
    long v = strtol(e->header_value, nullptr, 10);
    meta_int = v > 0 ? (int)v : 0;  // zero, negative or not a number: no metadata blocks
  } else if (strcasecmp(e->header_key, "content-type") == 0) {
    const char *v = e->header_value;
    if (strcasestr(v, "mpeg") || strcasestr(v, "mp3")) {
      hdr_codec = RadioCodec::Mp3;
    } else if (strcasestr(v, "aac")) {
      hdr_codec = RadioCodec::Aac;
    }
  }
  return ESP_OK;
}

// Codec from the first bytes when the server did not say: an ADTS header followed by another one.
static RadioCodec sniff(const uint8_t *b, int n)
{
  for (int i = 0; i + 7 <= n; i++) {
    if (b[i] == 0xFF && (b[i + 1] & 0xF6) == 0xF0) {
      int len = ((b[i + 3] & 3) << 11) | (b[i + 4] << 3) | (b[i + 5] >> 5);
      if (len >= 7 && i + len + 2 <= n && b[i + len] == 0xFF && (b[i + len + 1] & 0xF6) == 0xF0) return RadioCodec::Aac;
    }
  }
  return RadioCodec::Mp3;
}

static void reportTitle(const char *meta, int len)
{
  const char *k = "StreamTitle='";
  const char *p = (const char *)memmem(meta, len, k, strlen(k));
  if (!p || !title_cb) return;
  p += strlen(k);
  const char *end = meta + len;
  const char *q = p;
  while (q < end && !(q[0] == '\'' && (q + 1 == end || q[1] == ';' || q[1] == 0))) q++;
  char t[160];
  int n = std::min<int>(q - p, sizeof(t) - 1);
  memcpy(t, p, n);
  t[n] = 0;
  title_cb(t);
}

static bool push(const uint8_t *b, size_t n, uint32_t gen)
{
  while (n) {
    size_t s = xStreamBufferSend(ring, b, n, pdMS_TO_TICKS(100));
    b += s;
    n -= s;
    if (want_gen != gen) return false;
  }
  return true;
}

static void resetRing()
{
  while (xStreamBufferReset(ring) != pdPASS) vTaskDelay(pdMS_TO_TICKS(2));  // fails while the reader waits in it
}

static void run(const char *url, uint32_t gen)
{
  esp_http_client_config_t cfg = {};
  cfg.url = url;
  cfg.timeout_ms = 6000;
  cfg.crt_bundle_attach = esp_crt_bundle_attach;
  cfg.event_handler = onEvent;
  cfg.buffer_size = 2048;
  cfg.buffer_size_tx = 1024;
  cfg.disable_auto_redirect = true;
  cfg.user_agent = "phosphor";
  esp_http_client_handle_t c = esp_http_client_init(&cfg);
  if (!c) return;
  esp_http_client_set_header(c, "Icy-MetaData", "1");
  int status = 0;
  for (int hop = 0; hop <= MAX_REDIRECTS && want_gen == gen; hop++) {
    meta_int = 0;
    hdr_codec = RadioCodec::None;
    esp_err_t err = esp_http_client_open(c, 0);
    if (err != ESP_OK || esp_http_client_fetch_headers(c) < 0) {
      ESP_LOGW(TAG, "connect failed: %s", esp_err_to_name(err));
      status = -1;
      break;
    }
    status = esp_http_client_get_status_code(c);
    if (status >= 301 && status <= 308 && status != 304) {
      esp_http_client_set_redirection(c);
      esp_http_client_close(c);
      continue;
    }
    break;
  }
  if (status != 200 || want_gen != gen) {
    if (status > 0) ESP_LOGW(TAG, "HTTP %d", status);
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
    return;
  }
  ESP_LOGI(TAG, "connected, metaint %d, type %d", meta_int, (int)hdr_codec);

  uint8_t *rbuf = (uint8_t *)heap_caps_malloc(READ_CHUNK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  char *meta = (char *)heap_caps_malloc(16 * 255 + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!rbuf || !meta) {
    ESP_LOGE(TAG, "no memory for the read buffers");
    heap_caps_free(rbuf);
    heap_caps_free(meta);
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
    return;
  }
  RadioCodec codec = hdr_codec;
  int to_meta = meta_int;  // audio bytes before the next metadata block
  int meta_len = -1, meta_got = 0;
  bool first = true;
  while (rbuf && meta && want_gen == gen) {
    int n = esp_http_client_read(c, (char *)rbuf, READ_CHUNK);
    if (n <= 0) {
      ESP_LOGW(TAG, "stream ended (%d)", n);
      break;
    }
    if (first) {
      first = false;
      if (codec == RadioCodec::None) codec = sniff(rbuf, n);
      resetRing();
      buf_codec = (uint8_t)codec;
      buf_gen = gen;
    }
    int i = 0;
    while (i < n) {
      if (!meta_int || to_meta > 0) {
        int k = meta_int ? std::min(to_meta, n - i) : n - i;
        if (!push(rbuf + i, k, gen)) break;
        i += k;
        if (meta_int) to_meta -= k;
      } else if (meta_len < 0) {
        meta_len = rbuf[i++] * 16;
        meta_got = 0;
        if (!meta_len) {
          meta_len = -1;
          to_meta = meta_int;
        }
      } else {
        int k = std::min(meta_len - meta_got, n - i);
        memcpy(meta + meta_got, rbuf + i, k);
        meta_got += k;
        i += k;
        if (meta_got == meta_len) {
          reportTitle(meta, meta_len);
          meta_len = -1;
          to_meta = meta_int;
        }
      }
    }
  }
  heap_caps_free(rbuf);
  heap_caps_free(meta);
  esp_http_client_close(c);
  esp_http_client_cleanup(c);
}

static void netTask(void *)
{
  uint32_t served = 0;
  char url[256];
  for (;;) {
    if (want_gen == served) ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    served = want_gen;
    xSemaphoreTake(url_mx, portMAX_DELAY);
    strlcpy(url, url_next, sizeof(url));
    xSemaphoreGive(url_mx);
    if (url[0]) {
      run(url, served);
    }
    // Stopped, or the connection failed before any audio: say so with an empty buffer of this generation. A stream
    // that ended keeps its buffered audio; the radio task reconnects (Open) when it runs dry.
    if (want_gen == served && (!url[0] || buf_gen != served)) {
      resetRing();
      buf_codec = (uint8_t)RadioCodec::None;
      buf_gen = served;
    }
  }
}

bool RadioStream_Begin(void (*on_title)(const char *))
{
  title_cb = on_title;
  url_mx = xSemaphoreCreateMutex();
  uint8_t *store = (uint8_t *)heap_caps_malloc(RING_BYTES + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!store) return false;
  ring = xStreamBufferCreateStatic(RING_BYTES, 1, store, &ring_struct);
  xTaskCreatePinnedToCore(netTask, "radio_net", 6144, nullptr, 4, &task, 0);
  return true;
}

uint32_t RadioStream_Open(const char *url)
{
  xSemaphoreTake(url_mx, portMAX_DELAY);
  strlcpy(url_next, url ? url : "", sizeof(url_next));
  xSemaphoreGive(url_mx);
  uint32_t g = ++want_gen;
  xTaskNotifyGive(task);
  return g;
}

uint32_t RadioStream_Gen() { return buf_gen; }
RadioCodec RadioStream_Codec() { return (RadioCodec)buf_codec.load(); }
size_t RadioStream_Available() { return xStreamBufferBytesAvailable(ring); }

size_t RadioStream_Read(uint8_t *dst, size_t len, uint32_t wait_ms)
{
  return xStreamBufferReceive(ring, dst, len, pdMS_TO_TICKS(wait_ms));
}

#endif
