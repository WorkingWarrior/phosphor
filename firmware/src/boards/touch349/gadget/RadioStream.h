// Internet radio network side: one task fetches an HTTP(S) stream (redirects, ICY metadata) into a PSRAM ring buffer.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "RadioDec.h"

bool RadioStream_Begin(void (*on_title)(const char *));  // false: no memory for the ring
// Starts (or switches to) a stream; nullptr or "" stops it. Returns the new generation number.
uint32_t RadioStream_Open(const char *url);
// The generation whose bytes are in the buffer now, and its codec; until it equals the one Open returned, the
// buffer still belongs to the previous stream (or the headers have not arrived yet).
uint32_t RadioStream_Gen();
RadioCodec RadioStream_Codec();
size_t RadioStream_Available();
// Copies up to len bytes, waiting up to wait_ms for the first one. Returns the count.
size_t RadioStream_Read(uint8_t *dst, size_t len, uint32_t wait_ms);
