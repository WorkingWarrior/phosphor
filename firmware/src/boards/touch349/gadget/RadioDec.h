// Radio decoder: one compressed frame in, interleaved 16-bit PCM out.
#pragma once
#include <stdint.h>

enum class RadioCodec : uint8_t { None, Mp3, Aac };

// Largest frame a decoder returns: HE-AAC, 2048 samples per channel, stereo.
#define RADIO_DEC_MAX_SAMPLES (2048 * 2)

bool RadioDec_Open(RadioCodec c);
void RadioDec_Close();
// frame: one whole MP3 or ADTS frame of frame_len bytes. Returns samples per channel written to pcm (0 = nothing yet),
// or -1 when the frame did not decode.
int RadioDec_Decode(const uint8_t *frame, int frame_len, int16_t *pcm, int &rate, int &channels);
