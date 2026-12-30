// Radio decoders: Espressif esp_audio_codec (prebuilt library, fetched by build.sh) for MP3 and AAC / HE-AAC.
#ifdef BOARD_TOUCH349

#include "RadioDec.h"
#include <esp_mp3_dec.h>
#include <esp_aac_dec.h>

static RadioCodec codec = RadioCodec::None;
static void *dec = nullptr;

bool RadioDec_Open(RadioCodec c)
{
  RadioDec_Close();
  codec = c;
  esp_audio_err_t err = ESP_AUDIO_ERR_FAIL;
  if (c == RadioCodec::Mp3) {
    err = esp_mp3_dec_open(nullptr, 0, &dec);
  } else if (c == RadioCodec::Aac) {
    esp_aac_dec_cfg_t cfg = {};
    cfg.aac_plus_enable = true;  // HE-AAC (SBR / PS)
    err = esp_aac_dec_open(&cfg, sizeof(cfg), &dec);
  }
  if (err != ESP_AUDIO_ERR_OK) dec = nullptr;
  return dec != nullptr;
}

void RadioDec_Close()
{
  if (dec) {
    if (codec == RadioCodec::Mp3) esp_mp3_dec_close(dec);
    if (codec == RadioCodec::Aac) esp_aac_dec_close(dec);
  }
  dec = nullptr;
  codec = RadioCodec::None;
}

int RadioDec_Decode(const uint8_t *frame, int frame_len, int16_t *pcm, int &rate, int &channels)
{
  if (!dec) return -1;
  esp_audio_dec_in_raw_t raw = {};
  raw.buffer = (uint8_t *)frame;
  raw.len = frame_len;
  esp_audio_dec_out_frame_t out = {};
  out.buffer = (uint8_t *)pcm;
  out.len = RADIO_DEC_MAX_SAMPLES * sizeof(int16_t);
  esp_audio_dec_info_t info = {};
  esp_audio_err_t err = codec == RadioCodec::Mp3 ? esp_mp3_dec_decode(dec, &raw, &out, &info) : esp_aac_dec_decode(dec, &raw, &out, &info);
  if (err != ESP_AUDIO_ERR_OK) return -1;
  if (!out.decoded_size || !info.channel || info.bits_per_sample != 16) return 0;
  rate = info.sample_rate;
  channels = info.channel;
  return out.decoded_size / (2 * info.channel);
}

#endif
