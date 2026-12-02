#pragma once

// Wi-Fi setup portal: an open access point (192.168.4.1), a DNS server that answers every name with that address so
// phones open the page by themselves, and a small web server with the form (network, password, device name). Runs
// only while the HTTP API is off: both use port 80.

#include <string>

void Portal_Start(const char *ap_ssid, const std::string &name);
void Portal_Stop();
// A form someone sent since the last call: true once per save.
bool Portal_Saved(std::string &ssid, std::string &pass, std::string &name);
