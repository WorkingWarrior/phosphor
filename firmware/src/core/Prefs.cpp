#include "Prefs.h"

bool Prefs::begin(const char *ns, bool read_only)
{
  if (open_) return false;
  if (nvs_open(ns, read_only ? NVS_READONLY : NVS_READWRITE, &h_) != ESP_OK) return false;
  open_ = true;
  ro_ = read_only;
  return true;
}

void Prefs::end()
{
  if (!open_) return;
  nvs_close(h_);
  open_ = false;
}

bool Prefs::isKey(const char *key)
{
  return open_ && nvs_find_key(h_, key, nullptr) == ESP_OK;
}

bool Prefs::commit(esp_err_t err)
{
  return err == ESP_OK && nvs_commit(h_) == ESP_OK;
}

bool Prefs::remove(const char *key)
{
  return open_ && !ro_ && commit(nvs_erase_key(h_, key));
}

uint8_t Prefs::getUChar(const char *key, uint8_t def)
{
  uint8_t v;
  return open_ && nvs_get_u8(h_, key, &v) == ESP_OK ? v : def;
}

uint16_t Prefs::getUShort(const char *key, uint16_t def)
{
  uint16_t v;
  return open_ && nvs_get_u16(h_, key, &v) == ESP_OK ? v : def;
}

int32_t Prefs::getInt(const char *key, int32_t def)
{
  int32_t v;
  return open_ && nvs_get_i32(h_, key, &v) == ESP_OK ? v : def;
}

uint32_t Prefs::getUInt(const char *key, uint32_t def)
{
  uint32_t v;
  return open_ && nvs_get_u32(h_, key, &v) == ESP_OK ? v : def;
}

float Prefs::getFloat(const char *key, float def)
{
  float v;
  size_t len = sizeof(v);
  return open_ && nvs_get_blob(h_, key, &v, &len) == ESP_OK && len == sizeof(v) ? v : def;
}

String Prefs::getString(const char *key, const String &def)
{
  size_t len = 0;
  if (!open_ || nvs_get_str(h_, key, nullptr, &len) != ESP_OK || len == 0) return def;
  char *buf = (char *)malloc(len);
  if (!buf) return def;
  String v = nvs_get_str(h_, key, buf, &len) == ESP_OK ? String(buf) : def;
  free(buf);
  return v;
}

bool Prefs::putUChar(const char *key, uint8_t v) { return open_ && !ro_ && commit(nvs_set_u8(h_, key, v)); }
bool Prefs::putUShort(const char *key, uint16_t v) { return open_ && !ro_ && commit(nvs_set_u16(h_, key, v)); }
bool Prefs::putInt(const char *key, int32_t v) { return open_ && !ro_ && commit(nvs_set_i32(h_, key, v)); }
bool Prefs::putUInt(const char *key, uint32_t v) { return open_ && !ro_ && commit(nvs_set_u32(h_, key, v)); }
bool Prefs::putFloat(const char *key, float v) { return open_ && !ro_ && commit(nvs_set_blob(h_, key, &v, sizeof(v))); }
bool Prefs::putString(const char *key, const String &v) { return open_ && !ro_ && commit(nvs_set_str(h_, key, v.c_str())); }
