#pragma once

// The HTTP API on ESP-IDF's esp_http_server. Requests run in the server's own task, one at a time, alongside the main
// loop: a handler reaches what the loop owns (pages, the display, the settings) only through DeviceApi (core/
// DeviceApi.h), which posts to the loop's command queue and waits a bounded time, and wakes the loop when it is done so
// a change shows at once. The Req wrapper gives handlers WebServer-like arguments: the query string, a form body
// (urlencoded or the plain fields of a multipart one), and "plain" for any other body. A multipart file goes to the
// route's upload callback piece by piece (Start, Write..., End, or Aborted if the connection breaks), as WebServer did.

#include <esp_http_server.h>
#include <string>
#include <utility>
#include <vector>

namespace http {

enum class UploadStatus { Start, Write, End, Aborted };

struct Upload {
  UploadStatus status;
  std::string filename;
  const uint8_t *buf = nullptr;
  size_t currentSize = 0;
};

class Req {
 public:
  explicit Req(httpd_req_t *r) : raw(r) {}
  bool hasArg(const char *key) const;
  std::string arg(const char *key) const;  // "" when missing
  bool hasHeader(const char *key) const;
  std::string header(const char *key) const;
  void send(int code, const char *type, const std::string &body) { send(code, type, body.c_str(), body.size()); }
  void send(int code, const char *type, const char *body, size_t len);
  // The request carried a file and it arrived whole.
  bool uploadDone() const { return upload_end; }

  httpd_req_t *raw;
  std::vector<std::pair<std::string, std::string>> args;
  bool upload_end = false;
  bool sent = false;
};

using Handler = void (*)(Req &);
using UploadFn = void (*)(Req &, Upload &);

// Routes before begin(); a GET-and-POST route is registered once per method. before (optional) runs first, with only
// the headers and the URI read; like the handler, it may use only what is safe beside the loop (atomics, queues,
// DeviceApi, Board_WakeLoop) and may wait a bounded time for the loop.
void on(const char *uri, httpd_method_t method, Handler handler, UploadFn upload = nullptr, Handler before = nullptr);
void notFound(Handler handler);
bool begin(uint16_t port);

// application/x-www-form-urlencoded: '+' is a space, %XX a byte; anything else, a broken escape included, as it is.
std::string urlDecode(const char *s, size_t n);

}  // namespace http
