#ifdef BOARD_TOUCH349

#include "Radio.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include <stdlib.h>
#include "../../../core/Diag.h"
#include "../../../core/Str.h"
#include "../../../core/Snapshot.h"
#include "../../../core/PortLocks.h"
#include <freertos/queue.h>
#include <esp_log.h>
#include <algorithm>
#include <esp_timer.h>
#include <atomic>
#include <driver/i2s_std.h>
#include "RadioStream.h"
#include "RadioDec.h"
#include <math.h>
#include <string.h>
#include <esp_heap_caps.h>

// Waveshare ESP32-S3-Touch-LCD-3.49 audio: ES8311 DAC on the main I2C bus, I2S pins as in the vendor demo.
#define I2S_MCLK_PIN 7
#define I2S_BCLK_PIN 15
#define I2S_LRC_PIN 46
#define I2S_DOUT_PIN 45
#define ES8311_ADDR 0x18
#define CODEC_VOLUME 80      // DAC level; the stream volume does the rest (80 = loud, clean on this speaker)

#define STALL_RECONNECT_MS 9000
#define MAX_RETRIES 3
#define AMP_OFF_AFTER_MS 2000

static I2cMasterBus *bus = nullptr;
static i2c_master_dev_handle_t codec = nullptr;
static void (*amp)(bool) = nullptr;
static i2s_chan_handle_t tx = nullptr;
static std::atomic<bool> ready{ false };

// Commands from the UI (F-01): the latest one wins, so the queue holds one (xQueueOverwrite never blocks or fails);
// the task copies the URL out of the message, which carries its own sequence number. A command is pending from the
// moment it is sent until the task has acted on it (sent != handled), and Radio_State() reports the asked-for state
// meanwhile. want_on is what the user asked for and is written by the UI only.
struct RadioCmd {
  uint32_t seq;
  bool on;
  int16_t station;  // -1: a URL that is not a station (settings test)
  char url[256];
};
static QueueHandle_t cmd_q = nullptr;
static std::atomic<uint32_t> cmd_sent{ 0 }, cmd_handled{ 0 };
// Out of a stream the task sleeps until a command or a beep wakes it (or the amp is due off), instead of polling.
static TaskHandle_t task = nullptr;
static void wake()
{
  if (task) xTaskNotifyGive(task);
}
static std::atomic<bool> want_on{ false };
static std::atomic<int> station{ 3 };
static char url_cur[256] = "";  // radio task only
static std::atomic<RadioState> rstate{ RadioState::Off };  // what the task does; written by the task only
static std::atomic<int> volume_pct{ 60 };
static std::atomic<int64_t> ramp_start_ms{ 0 };  // 64-bit: atomic between the tasks
static std::atomic<uint32_t> ramp_ms{ 0 };       // stored after ramp_start_ms (release)

static SemaphoreHandle_t title_mx = nullptr;
static char title[160] = "";

// ---------- ES8311 ----------

static bool codecWrite(uint8_t reg, uint8_t val) { return bus->i2c_write_buff(codec, reg, &val, 1) == ESP_OK; }

static uint8_t codecRead(uint8_t reg)
{
  uint8_t val = 0;
  bus->i2c_read_buff(codec, reg, &val, 1);
  return val;
}

// Same register sequence as the vendor driver, fixed at 48 kHz / 16 bit with MCLK = 256 fs.
static bool codecBegin()
{
  i2c_device_config_t cfg = {};
  cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  cfg.device_address = ES8311_ADDR;
  cfg.scl_speed_hz = 300000;
  if (i2c_master_bus_add_device(bus->Get_I2cBusHandle(), &cfg, &codec) != ESP_OK) {
    return false;
  }
  bool ok = codecWrite(0x00, 0x1F);  // reset
  vTaskDelay(pdMS_TO_TICKS(20));
  ok &= codecWrite(0x00, 0x00);
  ok &= codecWrite(0x00, 0x80);  // power on
  ok &= codecWrite(0x01, 0x3F);  // all clocks
  ok &= codecWrite(0x06, codecRead(0x06) & ~(1 << 5));
  // 12.288 MHz MCLK, 48 kHz: pre_div 1, x1, adc/dac div 1, single speed, LRCK 256, BCLK div 4, OSR 0x10
  ok &= codecWrite(0x02, codecRead(0x02) & 0x07);
  ok &= codecWrite(0x03, 0x10);
  ok &= codecWrite(0x04, 0x10);
  ok &= codecWrite(0x05, 0x00);
  ok &= codecWrite(0x06, (codecRead(0x06) & 0xE0) | 3);
  ok &= codecWrite(0x07, codecRead(0x07) & 0xC0);
  ok &= codecWrite(0x08, 0xFF);
  ok &= codecWrite(0x09, codecRead(0x09) | (3 << 2));  // 16 bit in
  ok &= codecWrite(0x0A, codecRead(0x0A) | (3 << 2));  // 16 bit out
  ok &= codecWrite(0x0D, 0x01);  // analog power
  ok &= codecWrite(0x0E, 0x02);
  ok &= codecWrite(0x12, 0x00);  // DAC on
  ok &= codecWrite(0x13, 0x10);  // output driver
  ok &= codecWrite(0x1C, 0x6A);
  ok &= codecWrite(0x37, 0x08);  // DAC EQ bypass
  ok &= codecWrite(0x32, CODEC_VOLUME * 256 / 100 - 1);
  return ok;
}

// ---------- spectrum ----------

struct Biquad {
  float b0, b2, a1, a2, z1, z2;  // band-pass: b1 = 0, b2 = -b0
};

static Biquad bands[RADIO_BANDS];
static float energy[RADIO_BANDS];
static int energy_n = 0;
static float ref_db = 40;
// Everything the analysis gives the UI (F-02): filled by the radio task once per block (~43 ms) and published as one
// snapshot, so a reader never sees bars, beat or wave from two different blocks.
static RadioAnalysis ana_w;  // radio task only
static MuxSnapshot<RadioAnalysis, PortMuxLock> ana;
static int16_t decim_prev = 0;
static bool decim_odd = false;

// Beat tracking on the same blocks: spectral flux (rises in band energy, bass weighted) is the onset curve; its
// autocorrelation over the last ~5.5 s gives the tempo; a phase counter steps once per beat and onsets pull it in.
static constexpr float BLOCK_HZ = 24000.0f / 1024;  // ~23.4 blocks a second
static constexpr int ENV_N = 128, LAG_MIN = 7, LAG_MAX = 26;  // 200 .. 54 BPM
static float env[ENV_N];
static int env_i = 0, env_count = 0;
static float prev_db[RADIO_BANDS];
static float flux_mean = 0, flux_var = 0, lag_f = 11;
static float beat_conf = 0, beat_phase = 0;

// Stereo loudness (VU) and a short trace of the wave (oscilloscope), both auto-gained like the bands.
static float vu_sum[2];
static int16_t trace_buf[RADIO_TRACE];
static int trace_n = 0;
static float vu_ref = 2000, trace_ref = 2000;

static void tempoUpdate()
{
  // mean-removed autocorrelation of the onset curve; a soft preference around 120 BPM keeps octave jumps away
  float mean = 0;
  for (int i = 0; i < ENV_N; i++) mean += env[i];
  mean /= ENV_N;
  float r0 = 0;
  for (int i = 0; i < ENV_N; i++) r0 += (env[i] - mean) * (env[i] - mean);
  if (r0 < 1e-3f) {
    beat_conf *= 0.8f;
    return;
  }
  int best = 0;
  float best_v = 0, best_r = 0;
  static float rs[LAG_MAX + 1], vs[LAG_MAX + 1];
  for (int lag = LAG_MIN; lag <= LAG_MAX; lag++) {
    float r = 0;
    for (int i = 0; i + lag < ENV_N; i++) {
      int a = (env_i + i) % ENV_N, b = (env_i + i + lag) % ENV_N;
      r += (env[a] - mean) * (env[b] - mean);
    }
    r /= r0;
    float oct = log2f((60 * BLOCK_HZ / lag) / 105.0f);
    float v = r * expf(-oct * oct / (2 * 0.6f * 0.6f));
    rs[lag] = r;
    vs[lag] = v;
    if (v > best_v) {
      best_v = v;
      best_r = r;
      best = lag;
    }
  }
  if (!best) {
    beat_conf *= 0.8f;
    return;
  }
  // a song does not change speed by an octave: stay on the current tempo while it still scores close to the best
  int cur = std::clamp((int)lroundf(lag_f), LAG_MIN, LAG_MAX);
  float ratio = (float)best / cur;
  if (cur != best && (fabsf(ratio - 2) < 0.25f || fabsf(ratio - 0.5f) < 0.07f) && vs[cur] >= 0.7f * best_v) {
    best = cur;
    best_r = rs[cur];
  }
  // parabolic peak for a finer lag, then glide toward it (a jump of more than ~15% resets the glide)
  float lag = best;
  if (best > LAG_MIN && best < LAG_MAX) {
    float rm = 0, rp = 0;
    for (int i = 0; i + best + 1 < ENV_N; i++) {
      int a = (env_i + i) % ENV_N;
      rm += (env[a] - mean) * (env[(env_i + i + best - 1) % ENV_N] - mean);
      rp += (env[a] - mean) * (env[(env_i + i + best + 1) % ENV_N] - mean);
    }
    float rc = best_r * r0, den = rm - 2 * rc + rp;
    if (den < 0) lag += std::clamp(0.5f * (rm - rp) / den, -0.5f, 0.5f);
  }
  lag_f = fabsf(lag - lag_f) > lag_f * 0.15f ? lag : lag_f * 0.7f + lag * 0.3f;
  beat_conf = beat_conf * 0.6f + std::clamp(best_r, 0.0f, 1.0f) * 0.4f;
}

static void beatBlock(const float *db, float top)
{
  float flux = 0;
  for (int i = 0; i < RADIO_BANDS; i++) {
    float d = db[i] - prev_db[i];
    if (d > 0) flux += i < 5 ? 2 * d : d;
    prev_db[i] = db[i];
  }
  env[env_i] = flux;
  env_i = (env_i + 1) % ENV_N;
  if (env_count < ENV_N) env_count++;
  if (env_count == ENV_N && env_i % 12 == 0) tempoUpdate();  // twice a second

  float dev = flux - flux_mean;
  flux_mean += dev * 0.05f;
  flux_var += (dev * dev - flux_var) * 0.05f;
  bool onset = dev > 1.5f * sqrtf(flux_var) && flux > 2;

  beat_phase += 1.0f / lag_f;
  if (onset && beat_conf > 0.15f) {  // pull the phase toward the onset, harder when it lands near a beat
    float err = beat_phase < 0.5f ? -beat_phase : 1 - beat_phase;
    beat_phase += err * (fabsf(err) < 0.2f ? 0.35f : 0.1f);
  }
  if (beat_phase >= 1) {
    beat_phase -= 1;
    ana_w.beat_count++;
  } else if (beat_phase < 0) {
    beat_phase += 1;
  }
  bool loud = top > 25;
  ana_w.beat_on = loud && beat_conf > 0.12f && env_count == ENV_N;
  ana_w.beat_bpm = 60 * BLOCK_HZ / lag_f;
  ana_w.beat_strength = std::clamp(beat_conf * 2, 0.0f, 1.0f);
  ana_w.beat_phase = beat_phase;
  ana_w.block_ms = esp_timer_get_time() / 1000;
}

static void spectrumInit()
{
  const float fs = 24000, q = 1.8f;
  for (int i = 0; i < RADIO_BANDS; i++) {
    float f = 55.0f * powf(11000.0f / 55.0f, (float)i / (RADIO_BANDS - 1));
    float w0 = 2 * M_PI * f / fs, alpha = sinf(w0) / (2 * q), a0 = 1 + alpha;
    bands[i] = { alpha / a0, -alpha / a0, -2 * cosf(w0) / a0, (1 - alpha) / a0, 0, 0 };
  }
}

static void spectrumFeed(const int16_t *stereo, int frames)
{
  for (int n = 0; n < frames; n++) {
    int16_t mono = (stereo[2 * n] + stereo[2 * n + 1]) / 2;
    vu_sum[0] += (float)stereo[2 * n] * stereo[2 * n];
    vu_sum[1] += (float)stereo[2 * n + 1] * stereo[2 * n + 1];
    decim_odd = !decim_odd;
    if (decim_odd) {
      decim_prev = mono;
      continue;
    }
    float x = (mono + decim_prev) * 0.5f;
    if (trace_n < RADIO_TRACE * 2) {  // every other decimated sample: ~10 ms of wave at the start of each block
      if (!(trace_n & 1)) trace_buf[trace_n / 2] = (int16_t)x;
      trace_n++;
    }
    for (int i = 0; i < RADIO_BANDS; i++) {
      Biquad &b = bands[i];
      float y = b.b0 * x + b.z1;
      b.z1 = -b.a1 * y + b.z2;
      b.z2 = b.b2 * x - b.a2 * y;
      energy[i] += y * y;
    }
    if (++energy_n >= 1024) {  // ~43 ms
      float db[RADIO_BANDS], top = 0;
      for (int i = 0; i < RADIO_BANDS; i++) {
        db[i] = 10 * log10f(energy[i] / energy_n + 1) + i * 0.9f;  // tilt: treble carries less energy
        top = std::max(top, db[i]);
        energy[i] = 0;
      }
      ref_db = top > ref_db ? top : ref_db - 0.08f;  // auto gain: the loudest band sits near the top
      for (int i = 0; i < RADIO_BANDS; i++) {
        ana_w.levels[i] = (uint8_t)std::clamp((int)((db[i] - (ref_db - 30)) / 3.0f + 0.5f), 0, 10);
      }
      beatBlock(db, top);

      // VU: RMS per channel against a slowly falling reference, so the needles sit around 70% on a steady song
      float rms[2], peak = 0;
      for (int c = 0; c < 2; c++) {
        rms[c] = sqrtf(vu_sum[c] / (energy_n * 2));
        peak = std::max(peak, rms[c]);
        vu_sum[c] = 0;
      }
      // the reference follows the louder blocks of the last few seconds; 0 dB on the meter sits a little above it
      vu_ref = peak > vu_ref ? vu_ref * 0.9f + peak * 0.1f : std::max(vu_ref * 0.995f, 1.0f);
      for (int c = 0; c < 2; c++) ana_w.vu[c] = std::clamp(rms[c] / (vu_ref * 1.25f), 0.0f, 1.0f);

      int16_t tmax = 1;
      for (int i = 0; i < RADIO_TRACE; i++) tmax = std::max(tmax, (int16_t)std::abs(trace_buf[i]));
      trace_ref = tmax > trace_ref ? trace_ref * 0.7f + tmax * 0.3f : std::max(trace_ref * 0.99f, 2.0f);
      for (int i = 0; i < RADIO_TRACE; i++) ana_w.trace[i] = (int8_t)std::clamp((int)(trace_buf[i] * 90 / trace_ref), -100, 100);
      ana.publish(ana_w);
      trace_n = 0;
      energy_n = 0;
    }
  }
}

// ---------- beeps ----------

static portMUX_TYPE beep_mux = portMUX_INITIALIZER_UNLOCKED;
static int beep_hz = 0, beep_on_frames = 0, beep_gap_frames = 0, beep_left = 0;  // beeps still to start
static int beep_pos = 0;           // frames into the current beep (negative = still in the gap before it)
static float beep_phase = 0;
static std::atomic<int64_t> last_sound_ms{ 0 };

static bool beepActive()
{
  portENTER_CRITICAL(&beep_mux);
  bool on = beep_left > 0 || beep_pos < beep_on_frames;
  portEXIT_CRITICAL(&beep_mux);
  return on && beep_hz > 0;
}

// Adds the beep to (or writes it into) 48 kHz stereo frames. Works on a copy of the beep state so interrupts stay on
// while the samples are computed; a Radio_Beep in the meantime wins (generation check).
static uint32_t beep_gen = 0;

static void beepMix(int16_t *stereo, int frames, bool replace)
{
  portENTER_CRITICAL(&beep_mux);
  int hz = beep_hz, on = beep_on_frames, gap = beep_gap_frames, left = beep_left, pos = beep_pos;
  float phase = beep_phase;
  uint32_t gen = beep_gen;
  portEXIT_CRITICAL(&beep_mux);

  // follows the volume on the same square-law feel as the stream, so a quiet night stays quiet
  float v = volume_pct.load(std::memory_order_relaxed) / 100.0f;
  float level = std::max(40.0f, 9000 * v * v);
  float step = 2 * M_PI * hz / 48000.0f;
  for (int n = 0; n < frames; n++) {
    float s = 0;
    if (pos >= 0 && pos < on) {
      int edge = std::min(pos, on - 1 - pos);  // short fade in/out against clicks
      float env = edge < 240 ? edge / 240.0f : 1;
      s = sinf(phase) * level * env;
      phase += step;
      if (phase > 2 * M_PI) {
        phase -= 2 * M_PI;
      }
    }
    pos++;
    if (pos >= on && left > 0) {
      left--;
      pos = -gap;
    }
    for (int c = 0; c < 2; c++) {
      int v = (replace ? 0 : stereo[2 * n + c]) + (int)s;
      stereo[2 * n + c] = (int16_t)std::clamp(v, -32768, 32767);
    }
  }

  portENTER_CRITICAL(&beep_mux);
  if (gen == beep_gen) {
    beep_left = left;
    beep_pos = pos;
    beep_phase = phase;
  }
  portEXIT_CRITICAL(&beep_mux);
}

void Radio_Beep(int hz, int ms, int count, int gap_ms)
{
  portENTER_CRITICAL(&beep_mux);
  beep_hz = hz;
  beep_on_frames = ms * 48;
  beep_gap_frames = gap_ms * 48;
  beep_left = std::max(0, count - 1);
  beep_pos = 0;
  beep_phase = 0;
  beep_gen++;
  portEXIT_CRITICAL(&beep_mux);
  wake();
}

// ---------- stream ----------

#define OUT_FRAMES 480          // one I2S write: 10 ms at 48 kHz
#define IN_BYTES (12 * 1024)    // framer window: the largest ADTS frame (8 KiB) plus the next header
#define PREBUFFER_BYTES (12 * 1024)
#define RADIO_STACK 6144        // esp_audio_codec used ~2.3 KiB of it in a measured run

static float gain = 0.36f;
static uint32_t my_gen = 0;
static RadioCodec dec_codec = RadioCodec::None;
static uint8_t *inbuf = nullptr;
static int in_len = 0;
static bool prebuffering = true;
static int16_t pcm[RADIO_DEC_MAX_SAMPLES];
static int16_t outblk[OUT_FRAMES * 2];
static int out_n = 0;
static float rs_pos = 0;
static int rs_prev = 0;
static int64_t last_out_ms = 0;
static int64_t connect_ms = 0;

static void applyVolume()
{
  int v = volume_pct.load(std::memory_order_relaxed);
  uint32_t rm = ramp_ms.load(std::memory_order_acquire);
  if (rm) {
    int64_t t = (esp_timer_get_time() / 1000) - ramp_start_ms.load(std::memory_order_relaxed);
    if (t >= rm) {
      ramp_ms.compare_exchange_strong(rm, 0);  // a ramp the UI started meanwhile stays
    } else {
      v = 4 + (v - 4) * (int)t / (int)rm;
    }
  }
  gain = (float)(v * v) / 10000.0f;  // square law, as the audio library had it
}

// Every block goes out here: 48 kHz stereo after volume, then the spectrum sees it and beeps are mixed in.
static void flushOut()
{
  if (!out_n) return;
  spectrumFeed(outblk, out_n);
  if (beepActive()) {
    beepMix(outblk, out_n, false);
  }
  size_t written = 0;
  i2s_channel_write(tx, outblk, out_n * 4, &written, 1000);
  if (written) diag::radioArm(true);  // from now on an empty DMA queue is a gap in the stream
  out_n = 0;
  last_out_ms = esp_timer_get_time() / 1000;
}

// Mono mix (one speaker), linear resampling to 48 kHz, volume.
static void emit(const int16_t *in, int frames, int rate, int ch)
{
  float step = (float)rate / 48000.0f;
  for (int j = 0; j < frames; j++) {
    int m = ch == 1 ? in[j] : (in[ch * j] + in[ch * j + 1]) / 2;
    while (rs_pos < 1.0f) {
      float v = ((float)rs_prev + (float)(m - rs_prev) * rs_pos) * gain;
      int16_t s = (int16_t)std::clamp((int)v, -32768, 32767);
      outblk[2 * out_n] = s;
      outblk[2 * out_n + 1] = s;
      if (++out_n == OUT_FRAMES) flushOut();
      rs_pos += step;
    }
    rs_pos -= 1.0f;
    rs_prev = m;
  }
}

static int mp3Len(const uint8_t *h)
{
  if (h[0] != 0xFF || (h[1] & 0xE0) != 0xE0) return 0;
  int ver = (h[1] >> 3) & 3;  // 0 MPEG 2.5, 1 reserved, 2 MPEG 2, 3 MPEG 1
  int layer = (h[1] >> 1) & 3;
  int bri = h[2] >> 4, sri = (h[2] >> 2) & 3, pad = (h[2] >> 1) & 1;
  if (ver == 1 || layer != 1 || bri == 0 || bri == 15 || sri == 3) return 0;  // Layer III only, no free format
  static const uint16_t br1[] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 };
  static const uint16_t br2[] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 };
  static const uint16_t srt[] = { 44100, 48000, 32000 };
  int rate = srt[sri] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2);
  return (ver == 3 ? 144000 * br1[bri] : 72000 * br2[bri]) / rate + pad;
}

static int adtsLen(const uint8_t *h)
{
  if (h[0] != 0xFF || (h[1] & 0xF6) != 0xF0 || ((h[2] >> 2) & 15) > 12) return 0;
  int len = ((h[3] & 3) << 11) | (h[4] << 3) | (h[5] >> 5);
  return len >= 7 ? len : 0;
}

static void resetPipe()
{
  RadioDec_Close();
  dec_codec = RadioCodec::None;
  in_len = 0;
  out_n = 0;
  rs_pos = 0;
  rs_prev = 0;
  prebuffering = true;
  diag::radioArm(false);
  last_out_ms = 0;  // the previous stream's last block may share the connect millisecond
}

// One step of the pipeline: take bytes from the ring, find one frame, decode it, play it.
static void pump()
{
  if (RadioStream_Gen() != my_gen || RadioStream_Codec() == RadioCodec::None) {
    vTaskDelay(pdMS_TO_TICKS(20));  // headers not in yet, or the connection failed (the stall timer handles that)
    return;
  }
  RadioCodec c = RadioStream_Codec();
  if (c != dec_codec) {
    if (!RadioDec_Open(c)) {
      ESP_LOGE("radio", "decoder open failed");
      vTaskDelay(pdMS_TO_TICKS(100));
      return;
    }
    dec_codec = c;
    ESP_LOGI("radio", "%s", c == RadioCodec::Mp3 ? "MP3" : "AAC");
  }
  if (prebuffering) {
    if (RadioStream_Available() < PREBUFFER_BYTES) {
      vTaskDelay(pdMS_TO_TICKS(20));
      return;
    }
    prebuffering = false;
  }
  diag::radioRingFill(RadioStream_Available());
  if (in_len < IN_BYTES) {
    in_len += RadioStream_Read(inbuf + in_len, IN_BYTES - in_len, 0);
  }
  int (*flen)(const uint8_t *) = c == RadioCodec::Mp3 ? mp3Len : adtsLen;
  int i = 0, len = 0;
  while (i + 6 <= in_len) {
    int l = flen(inbuf + i);
    if (l) {
      if (i + l + 6 > in_len) break;  // the whole frame and the next header are not in yet
      if (flen(inbuf + i + l)) {
        len = l;
        break;
      }
    }
    i++;
  }
  if (!len) {
    // no whole frame: keep the tail that may start one, and wait for the ring
    if (i + 6 > in_len) i = std::max(0, in_len - 5);
    if (in_len == IN_BYTES && i == 0) i = 1;  // window full of nothing usable
    memmove(inbuf, inbuf + i, in_len - i);
    in_len -= i;
    if (RadioStream_Available() == 0) {
      prebuffering = true;  // ran dry: gather a buffer again instead of stuttering
      diag::radioDry();
      diag::radioArm(false);
    }
    return;
  }
  int rate = 0, ch = 0;
  int n = RadioDec_Decode(inbuf + i, len, pcm, rate, ch);
  i += len;
  memmove(inbuf, inbuf + i, in_len - i);
  in_len -= i;
  if (n > 0 && rate > 0) {
    emit(pcm, n, rate, ch);  // a frame that did not decode (n < 0) is skipped
  }
}

static void connect(int idx)
{
  connect_ms = esp_timer_get_time() / 1000;
  if (idx >= 0) station = idx;
  rstate = RadioState::Connecting;
  xSemaphoreTake(title_mx, portMAX_DELAY);
  title[0] = 0;
  xSemaphoreGive(title_mx);
  amp(true);
  ESP_LOGI("radio", "connect, internal free=%u largest=%u",
                heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  resetPipe();
  my_gen = RadioStream_Open(url_cur);
}

static void stopStream()
{
  resetPipe();
  my_gen = RadioStream_Open(nullptr);
}

static void radioTask(void *)
{
  int64_t last_ok_ms = 0;
  int retries = 0;
  bool amp_on = false;
  static int16_t beep_buf[480 * 2];
  static RadioCmd cmd;  // 264 B: off the task's stack
  for (;;) {
    if (xQueueReceive(cmd_q, &cmd, 0) == pdTRUE) {
      if (cmd.on) {
        retries = 0;
        last_ok_ms = (esp_timer_get_time() / 1000);
        strlcpy(url_cur, cmd.url, sizeof(url_cur));
        connect(cmd.station);
      } else {
        stopStream();
        rstate = RadioState::Off;
      }
      cmd_handled.store(cmd.seq, std::memory_order_release);  // after rstate: a reader that sees it sees the state
    }
    RadioState rs = rstate.load(std::memory_order_relaxed);
    bool streaming = rs == RadioState::Connecting || rs == RadioState::Playing;
    bool running = false;
    if (streaming) {
      applyVolume();
      pump();
      running = last_out_ms >= connect_ms && (esp_timer_get_time() / 1000) - last_out_ms < 1000;
      if (running) {
        if (rstate.load(std::memory_order_relaxed) == RadioState::Connecting) {
          rstate = RadioState::Playing;
          ESP_LOGI("radio", "playing after %d ms", (int)(esp_timer_get_time() / 1000 - connect_ms));
        }
        last_ok_ms = (esp_timer_get_time() / 1000);
        last_sound_ms = (esp_timer_get_time() / 1000);
        retries = 0;
      } else if ((esp_timer_get_time() / 1000) - last_ok_ms > STALL_RECONNECT_MS) {
        if (retries++ < MAX_RETRIES) {
          last_ok_ms = (esp_timer_get_time() / 1000);
          connect(station.load(std::memory_order_relaxed));
        } else {
          stopStream();
          rstate = RadioState::Failed;
        }
      }
    }
    if (beepActive() && !running) {
      if (!amp_on) {
        amp(true);
        amp_on = true;
        vTaskDelay(pdMS_TO_TICKS(30));
      }
      beepMix(beep_buf, 480, true);
      size_t written = 0;
      i2s_channel_write(tx, beep_buf, sizeof(beep_buf), &written, 100);
      last_sound_ms = (esp_timer_get_time() / 1000);
      continue;
    }
    bool sounding = streaming || (esp_timer_get_time() / 1000) - last_sound_ms < AMP_OFF_AFTER_MS;
    if (sounding != amp_on) {
      amp(sounding);
      amp_on = sounding;
    }
    if (!streaming) {
      int64_t quiet = (esp_timer_get_time() / 1000) - last_sound_ms;
      ulTaskNotifyTake(pdTRUE, amp_on ? pdMS_TO_TICKS(quiet < AMP_OFF_AFTER_MS ? AMP_OFF_AFTER_MS - quiet : 1) : portMAX_DELAY);
    }
  }
}

// The DMA queue had no new block to send (it repeats silence, auto_clear): an underrun if a stream is playing.
static bool onSendQueueEmpty(i2s_chan_handle_t, i2s_event_data_t *, void *)
{
  diag::radioUnderrunFromIsr();
  return false;
}

// 48 kHz, 16 bit stereo, MCLK = 256 fs (what codecBegin set the ES8311 for). TX only.
static bool i2sBegin()
{
  i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  cc.dma_desc_num = 8;
  cc.dma_frame_num = OUT_FRAMES;
  cc.auto_clear = true;  // silence when nothing is written
  if (i2s_new_channel(&cc, &tx, nullptr) != ESP_OK) return false;
  i2s_std_config_t sc = {};
  sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(48000);
  sc.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
  sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  sc.gpio_cfg.mclk = (gpio_num_t)I2S_MCLK_PIN;
  sc.gpio_cfg.bclk = (gpio_num_t)I2S_BCLK_PIN;
  sc.gpio_cfg.ws = (gpio_num_t)I2S_LRC_PIN;
  sc.gpio_cfg.dout = (gpio_num_t)I2S_DOUT_PIN;
  sc.gpio_cfg.din = I2S_GPIO_UNUSED;
  if (i2s_channel_init_std_mode(tx, &sc) != ESP_OK) return false;
  i2s_event_callbacks_t cb = {};
  cb.on_send_q_ovf = onSendQueueEmpty;
  i2s_channel_register_event_callback(tx, &cb, nullptr);  // /diag only: playback works without it
  return i2s_channel_enable(tx) == ESP_OK;
}

static void onTitle(const char *t)
{
  xSemaphoreTake(title_mx, portMAX_DELAY);
  strlcpy(title, t, sizeof(title));
  xSemaphoreGive(title_mx);
}

void Radio_Begin(I2cMasterBus *i2c, void (*amp_fn)(bool))
{
  bus = i2c;
  amp = amp_fn;
  title_mx = xSemaphoreCreateMutex();
  cmd_q = xQueueCreate(1, sizeof(RadioCmd));
  spectrumInit();
  if (!codecBegin()) {
    ESP_LOGE("radio", "ES8311 not answering");
  }
  if (!i2sBegin()) {
    ESP_LOGE("radio", "I2S init failed");
  }
  inbuf = (uint8_t *)heap_caps_malloc(IN_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!cmd_q || !inbuf || !RadioStream_Begin(onTitle)) {
    ESP_LOGE("radio", "no memory for the stream buffers, radio off");
    return;
  }
  xTaskCreatePinnedToCore(radioTask, "radio", RADIO_STACK, nullptr, 3, &task, 0);
  ready.store(true, std::memory_order_release);
  ESP_LOGI("radio", "ready");
}

bool Radio_Ready() { return ready.load(std::memory_order_acquire); }

// UI side: the latest command replaces one the task has not taken yet.
static void send(bool on, int idx, const char *url)
{
  if (!cmd_q) return;
  static RadioCmd c;  // UI task only (HTTP handlers run with the loop parked under http::lock)
  c.seq = cmd_sent.load(std::memory_order_relaxed) + 1;
  c.on = on;
  c.station = (int16_t)idx;
  strlcpy(c.url, url ? url : "", sizeof(c.url));
  want_on.store(on, std::memory_order_relaxed);
  cmd_sent.store(c.seq, std::memory_order_release);
  xQueueOverwrite(cmd_q, &c);
  wake();
}

void Radio_Play(int idx)
{
  if (idx < 0 || idx >= settings::stationCount()) {
    return;
  }
  station.store(idx, std::memory_order_relaxed);
  send(true, idx, settings::station(idx).url.c_str());
}

void Radio_Select(int idx)
{
  if (idx >= 0 && idx < settings::stationCount()) {
    station.store(idx, std::memory_order_relaxed);
  }
}

void Radio_PlayUrl(const char *url) { send(true, -1, url); }

void Radio_Stop()
{
  ramp_ms.store(0, std::memory_order_relaxed);
  send(false, -1, nullptr);
}

void Radio_Toggle()
{
  if (Radio_On()) {
    Radio_Stop();
  } else {
    Radio_Play(station.load(std::memory_order_relaxed));
  }
}

RadioState Radio_State()
{
  bool pending = cmd_handled.load(std::memory_order_acquire) != cmd_sent.load(std::memory_order_relaxed);
  if (pending) return want_on.load(std::memory_order_relaxed) ? RadioState::Connecting : RadioState::Off;
  return rstate.load(std::memory_order_relaxed);
}
bool Radio_On() { return want_on.load(std::memory_order_relaxed); }
bool Radio_Active()
{
  RadioState s = Radio_State();
  return s == RadioState::Connecting || s == RadioState::Playing;
}
int Radio_Station() { return station.load(std::memory_order_relaxed); }

std::string Radio_Title()
{
  if (!title_mx) {
    return std::string();
  }
  xSemaphoreTake(title_mx, portMAX_DELAY);
  std::string t = title;
  xSemaphoreGive(title_mx);
  str::trim(t);
  return t;
}

int Radio_Volume() { return volume_pct.load(std::memory_order_relaxed); }

void Radio_SetVolume(int pct)
{
  volume_pct.store(std::clamp(pct, 0, 100), std::memory_order_relaxed);
  ramp_ms.store(0, std::memory_order_relaxed);
}

void Radio_RampVolume(uint32_t ms)
{
  ramp_start_ms.store(esp_timer_get_time() / 1000, std::memory_order_relaxed);
  ramp_ms.store(ms, std::memory_order_release);
}

RadioAnalysis Radio_Analysis()
{
  RadioAnalysis a = ana.read();
  int64_t now = esp_timer_get_time() / 1000;
  bool playing = rstate.load(std::memory_order_relaxed) == RadioState::Playing;
  if (!playing) {
    RadioAnalysis z{};
    z.beat_bpm = a.beat_bpm;
    z.beat_count = a.beat_count;
    z.beat_phase = a.beat_phase;
    z.block_ms = a.block_ms;
    a = z;
  }
  a.live = playing && now - a.block_ms < 300;
  return a;
}

void Radio_Levels(uint8_t out[RADIO_BANDS])
{
  RadioAnalysis a = Radio_Analysis();
  memcpy(out, a.levels, RADIO_BANDS);
}

RadioBeat Radio_Beat()
{
  RadioAnalysis a = Radio_Analysis();
  RadioBeat b{};
  b.on = a.live && a.beat_on;
  b.bpm = a.beat_bpm;
  b.strength = a.live ? a.beat_strength : 0;
  b.count = a.beat_count;
  // the tracker runs per block (~43 ms); carry the phase forward to now so the dancers move smoothly
  float per_ms = a.beat_bpm / 60000.0f;
  float ph = a.beat_phase + (float)((esp_timer_get_time() / 1000) - a.block_ms) * per_ms;
  b.phase = ph - floorf(ph);
  if (ph >= 1) b.count += (uint32_t)ph;
  return b;
}

void Radio_Vu(float &left, float &right)
{
  RadioAnalysis a = Radio_Analysis();
  left = a.vu[0];
  right = a.vu[1];
}

void Radio_Trace(int8_t out[RADIO_TRACE])
{
  RadioAnalysis a = Radio_Analysis();
  memcpy(out, a.trace, RADIO_TRACE);
}

#endif
