#pragma once

// One blocking GET on ESP-IDF's esp_http_client, for the small JSON bodies the firmware fetches (weather, city lookup,
// update manifest). https checks the server against IDF's certificate bundle. Name lookups go through lwIP's
// getaddrinfo, which takes the TCP/IP core lock.

#include <cstddef>
#include <string>

// The HTTP status (200, 404, ...), or a negative esp_err_t when no answer came (no connection, timeout, TLS). The body
// is read only for a 200 and only up to max_len bytes; a longer one is cut there and returns -1.
int Http_Get(const char *url, std::string &body, int timeout_ms, size_t max_len = 16384);
