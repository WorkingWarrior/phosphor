#pragma once

// Small key-value store on ESP-IDF's NVS, a drop-in for the part of Arduino's Preferences this firmware uses. It keeps
// Preferences' on-flash types (bool as u8, float as a 4-byte blob, strings as NVS strings) so values saved by earlier
// firmware read back unchanged, and like Preferences it commits after every write. NVS itself is set up before setup()
// runs (systemInit in main/main.cpp).

#include <nvs.h>
#include <cstdint>
#include <string>

class Prefs {
 public:
  ~Prefs() { end(); }
  // False when already open, or when a read-only open finds no such namespace (then every get returns its default).
  bool begin(const char *ns, bool read_only = false);
  void end();

  bool isKey(const char *key);
  bool remove(const char *key);

  bool getBool(const char *key, bool def = false) { return getUChar(key, def) != 0; }
  uint8_t getUChar(const char *key, uint8_t def = 0);
  uint16_t getUShort(const char *key, uint16_t def = 0);
  int32_t getInt(const char *key, int32_t def = 0);
  uint32_t getUInt(const char *key, uint32_t def = 0);
  float getFloat(const char *key, float def = 0);
  std::string getString(const char *key, const char *def = "");

  bool putBool(const char *key, bool v) { return putUChar(key, v ? 1 : 0); }
  bool putUChar(const char *key, uint8_t v);
  bool putUShort(const char *key, uint16_t v);
  bool putInt(const char *key, int32_t v);
  bool putUInt(const char *key, uint32_t v);
  bool putFloat(const char *key, float v);
  bool putString(const char *key, const char *v);

 private:
  bool commit(esp_err_t err);
  nvs_handle_t h_ = 0;
  bool open_ = false, ro_ = false;
};
