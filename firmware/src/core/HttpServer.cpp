#include "HttpServer.h"
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <atomic>
#include <string.h>
#include "Board.h"
#include "Str.h"
#include "Watchdog.h"

namespace http {

namespace {

struct Route {
  const char *uri;
  httpd_method_t method;
  Handler handler;
  UploadFn upload;
  Handler before;
};

std::vector<Route *> routes;
Handler not_found = nullptr;
httpd_handle_t server = nullptr;
std::atomic<int64_t> progress_ms{ 0 };  // the request in hand last received data

constexpr size_t MAX_BODY = 32 * 1024;   // a form or settings text; files go through the multipart path
constexpr size_t MAX_FIELD = 1024;       // a plain field of a multipart form
constexpr size_t MAX_PART_HEAD = 2048;
constexpr size_t CHUNK = 2048;
constexpr int RECV_TRIES = 3;            // socket timeouts in a row before giving up

// Created on first use, by whichever task comes first (the loop's lock() can run before begin()); a function-local
// static is initialised once even when the web server's task and the loop ask at the same time.
SemaphoreHandle_t mutex()
{
  static SemaphoreHandle_t mx = xSemaphoreCreateMutex();
  return mx;
}

const char *statusText(int code)
{
  switch (code) {
    case 200: return "200 OK";
    case 400: return "400 Bad Request";
    case 401: return "401 Unauthorized";
    case 403: return "403 Forbidden";
    case 404: return "404 Not Found";
    case 413: return "413 Payload Too Large";
    case 500: return "500 Internal Server Error";
    case 501: return "501 Not Implemented";
    default: return "500 Internal Server Error";
  }
}

int hexVal(char c)
{
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

}  // namespace

std::string urlDecode(const char *s, size_t n)
{
  std::string out;
  out.reserve(n);
  for (size_t i = 0; i < n; i++) {
    char c = s[i];
    if (c == '+') {
      out += ' ';
    } else if (c == '%' && i + 2 < n && hexVal(s[i + 1]) >= 0 && hexVal(s[i + 2]) >= 0) {
      out += (char)(hexVal(s[i + 1]) * 16 + hexVal(s[i + 2]));
      i += 2;
    } else {
      out += c;
    }
  }
  return out;
}

namespace {

// "a=1&b=two" into args, decoded.
void parsePairs(const char *s, size_t n, std::vector<std::pair<std::string, std::string>> &args)
{
  size_t i = 0;
  while (i < n) {
    size_t end = i;
    while (end < n && s[end] != '&') end++;
    size_t eq = i;
    while (eq < end && s[eq] != '=') eq++;
    if (end > i) {
      std::string key = urlDecode(s + i, eq - i);
      std::string value = eq < end ? urlDecode(s + eq + 1, end - eq - 1) : std::string();
      args.emplace_back(key, value);
    }
    i = end + 1;
  }
}

std::string headerOf(httpd_req_t *r, const char *key)
{
  size_t len = httpd_req_get_hdr_value_len(r, key);
  if (!len) return std::string();
  std::vector<char> buf(len + 1);
  if (httpd_req_get_hdr_value_str(r, key, buf.data(), buf.size()) != ESP_OK) return std::string();
  return std::string(buf.data());
}

// Some bytes of the body: > 0 read, <= 0 the connection failed.
int recvSome(httpd_req_t *r, uint8_t *buf, size_t n)
{
  for (int tries = 0; tries < RECV_TRIES; tries++) {
    int got = httpd_req_recv(r, (char *)buf, n);
    if (got > 0) {
      progress_ms = (esp_timer_get_time() / 1000);
      return got;
    }
    if (got != HTTPD_SOCK_ERR_TIMEOUT) return -1;
  }
  return -1;
}

bool readBody(httpd_req_t *r, std::string &out)
{
  size_t left = r->content_len;
  if (left > MAX_BODY) return false;
  out.reserve(left);
  uint8_t tmp[256];
  while (left) {
    int got = recvSome(r, tmp, left < sizeof(tmp) ? left : sizeof(tmp));
    if (got <= 0) return false;
    out.append((const char *)tmp, (size_t)got);
    left -= got;
  }
  return true;
}

// The value of key="..." in a part header (Content-Disposition), "" with found = false when it is not there.
std::string quoted(const char *head, const char *key, bool &found)
{
  std::string pat = std::string(key) + "=\"";
  const char *p = head;
  while ((p = strstr(p, pat.c_str())) != nullptr) {
    // a whole word: not the tail of "filename" when looking for "name"
    if (p == head || p[-1] == ' ' || p[-1] == ';') break;
    p += pat.size();
  }
  found = p != nullptr;
  if (!p) return std::string();
  p += pat.size();
  const char *end = strchr(p, '"');
  return end ? std::string(p, (size_t)(end - p)) : std::string();
}

// multipart/form-data: plain fields into args, a file part to the upload callback. The body is read as if it began
// with "\r\n", so every boundary, the first one too, is "\r\n--" + boundary. Data that might be the start of a
// boundary is held back until the next read settles it.
bool readMultipart(Req &q, const std::string &boundary, UploadFn upload)
{
  const std::string delim = "\r\n--" + boundary;
  const size_t dlen = delim.size();
  std::vector<uint8_t> buf;
  buf.reserve(CHUNK + dlen + MAX_PART_HEAD);
  buf.push_back('\r');
  buf.push_back('\n');
  size_t left = q.raw->content_len;
  uint8_t tmp[CHUNK];
  enum { PREAMBLE, AFTER_DELIM, HEADERS, DATA } st = PREAMBLE;
  bool is_file = false, file_open = false;
  std::string field_name, field_value;
  Upload up;

  auto fill = [&]() -> bool {
    if (!left) return false;
    int got = recvSome(q.raw, tmp, left < CHUNK ? left : CHUNK);
    if (got <= 0) return false;
    left -= got;
    buf.insert(buf.end(), tmp, tmp + got);
    return true;
  };
  auto emit = [&](size_t n) {
    if (!n) return;
    if (is_file) {
      if (upload) {
        up.status = UploadStatus::Write;
        up.buf = buf.data();
        up.currentSize = n;
        upload(q, up);
      }
    } else if (field_value.size() + n <= MAX_FIELD) {
      field_value.append((const char *)buf.data(), n);
    }
    buf.erase(buf.begin(), buf.begin() + n);
  };
  auto fail = [&]() {
    if (file_open && upload) {
      up.status = UploadStatus::Aborted;
      up.buf = nullptr;
      up.currentSize = 0;
      upload(q, up);
    }
    return false;
  };

  for (;;) {
    if (st == PREAMBLE || st == DATA) {
      const uint8_t *hit = (const uint8_t *)memmem(buf.data(), buf.size(), delim.c_str(), dlen);
      if (hit) {
        size_t at = hit - buf.data();
        if (st == DATA) {
          emit(at);
          if (is_file) {
            if (upload) {
              up.status = UploadStatus::End;
              up.buf = nullptr;
              up.currentSize = 0;
              upload(q, up);
            }
            file_open = false;
            q.upload_end = true;
          } else {
            q.args.emplace_back(field_name, field_value);
          }
          at = 0;
        }
        buf.erase(buf.begin(), buf.begin() + at + dlen);
        st = AFTER_DELIM;
        continue;
      }
      if (buf.size() >= dlen) {  // all but what could be the start of a boundary
        size_t keep = dlen - 1;
        if (st == DATA) emit(buf.size() - keep);
        else buf.erase(buf.begin(), buf.end() - keep);
      }
      if (!fill()) return fail();
    } else if (st == AFTER_DELIM) {
      if (buf.size() < 2) {
        if (!fill()) return fail();
        continue;
      }
      if (buf[0] == '-' && buf[1] == '-') break;  // the closing boundary
      if (buf[0] != '\r' || buf[1] != '\n') return fail();
      buf.erase(buf.begin(), buf.begin() + 2);
      st = HEADERS;
    } else {  // HEADERS
      const uint8_t *hit = (const uint8_t *)memmem(buf.data(), buf.size(), "\r\n\r\n", 4);
      if (!hit) {
        if (buf.size() > MAX_PART_HEAD || !fill()) return fail();
        continue;
      }
      size_t at = hit - buf.data();
      std::string head((const char *)buf.data(), at);
      buf.erase(buf.begin(), buf.begin() + at + 4);
      bool has_name, has_file;
      field_name = quoted(head.c_str(), "name", has_name);
      std::string filename = quoted(head.c_str(), "filename", has_file);
      field_value.clear();
      is_file = has_file;
      st = DATA;
      if (is_file) {
        file_open = true;
        if (upload) {
          up.status = UploadStatus::Start;
          up.filename = filename;
          up.buf = nullptr;
          up.currentSize = 0;
          upload(q, up);
        }
      }
    }
  }
  while (left) {  // the epilogue, if any
    if (!fill()) break;
    buf.clear();
  }
  return true;
}

// Arguments of the request: the query string, then the body by its type.
bool parseRequest(Req &q, UploadFn upload)
{
  size_t qlen = httpd_req_get_url_query_len(q.raw);
  if (qlen) {
    std::vector<char> query(qlen + 1);
    if (httpd_req_get_url_query_str(q.raw, query.data(), query.size()) == ESP_OK) {
      parsePairs(query.data(), qlen, q.args);
    }
  }
  if (!q.raw->content_len) return true;
  std::string type = headerOf(q.raw, "Content-Type");
  if (type.starts_with("multipart/form-data")) {
    size_t b = type.find("boundary=");
    if (b == std::string::npos) return false;
    std::string boundary = type.substr(b + 9);
    size_t semi = boundary.find(';');
    if (semi != std::string::npos) boundary.erase(semi);
    str::trim(boundary);
    if (boundary.starts_with("\"") && boundary.ends_with("\"") && boundary.size() >= 2) {
      boundary = boundary.substr(1, boundary.size() - 2);
    }
    return !boundary.empty() && readMultipart(q, boundary, upload);
  }
  std::string body;
  if (!readBody(q.raw, body)) return false;
  if (type.starts_with("application/x-www-form-urlencoded")) {
    parsePairs(body.c_str(), body.size(), q.args);
  } else {
    q.args.emplace_back("plain", body);
  }
  return true;
}

void run(Req &q, Handler handler, UploadFn upload)
{
  xSemaphoreTake(mutex(), portMAX_DELAY);
  progress_ms = (esp_timer_get_time() / 1000);
  bool ok = parseRequest(q, upload);
  if (ok) {
    handler(q);
    if (!q.sent) q.send(500, "text/plain", "no reply\n");
  }
  xSemaphoreGive(mutex());
  Board_WakeLoop();
  if (!ok && !q.sent) {
    httpd_resp_send_err(q.raw, HTTPD_400_BAD_REQUEST, "bad request");
  }
}

esp_err_t dispatch(httpd_req_t *r)
{
  Route *route = (Route *)r->user_ctx;
  Req q(r);
  if (route->before) route->before(q);  // without the lock: see on()
  run(q, route->handler, route->upload);
  return ESP_OK;
}

esp_err_t notFoundHandler(httpd_req_t *r, httpd_err_code_t)
{
  if (!not_found) return ESP_FAIL;
  Req q(r);
  run(q, not_found, nullptr);
  return ESP_OK;
}

}  // namespace

bool Req::hasArg(const char *key) const
{
  for (auto &a : args)
    if (a.first == key) return true;
  return false;
}

std::string Req::arg(const char *key) const
{
  for (auto &a : args)
    if (a.first == key) return a.second;
  return std::string();
}

bool Req::hasHeader(const char *key) const
{
  return httpd_req_get_hdr_value_len(raw, key) > 0;
}

std::string Req::header(const char *key) const
{
  return headerOf(raw, key);
}

void Req::send(int code, const char *type, const char *body, size_t len)
{
  httpd_resp_set_status(raw, statusText(code));
  httpd_resp_set_type(raw, type);
  httpd_resp_send(raw, body, len);
  sent = true;
}

void on(const char *uri, httpd_method_t method, Handler handler, UploadFn upload, Handler before)
{
  routes.push_back(new Route{ uri, method, handler, upload, before });
}

void notFound(Handler handler)
{
  not_found = handler;
}

bool begin(uint16_t port)
{
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.server_port = port;
  cfg.max_uri_handlers = routes.size();
  cfg.stack_size = 10240;  // handlers run board commands and settings, which ran on the loop task's stack before
  cfg.lru_purge_enable = true;
  if (httpd_start(&server, &cfg) != ESP_OK) return false;
  for (Route *route : routes) {
    httpd_uri_t u = {};
    u.uri = route->uri;
    u.method = route->method;
    u.handler = dispatch;
    u.user_ctx = route;
    httpd_register_uri_handler(server, &u);
  }
  httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, notFoundHandler);
  return true;
}

void lock()
{
  while (xSemaphoreTake(mutex(), pdMS_TO_TICKS(1000)) != pdTRUE) {
    if ((esp_timer_get_time() / 1000) - progress_ms < 10000) Watchdog_Feed();
  }
}

void unlock()
{
  xSemaphoreGive(mutex());
}

}  // namespace http
