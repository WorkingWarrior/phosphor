#pragma once

// The radio page's two looks, picked by holding them on the page or by HTTP /cmd name=radioface: the companion left of
// the equalizer (a dancing couple, a cassette or nothing) and the equalizer's look (bars, peaks, mirror, VU needles,
// oscilloscope). Kept in NVS "radio" ("slot", "eq"); read on first use.

#include <stdint.h>
#include <string>

namespace radio_looks {

enum Slot : uint8_t { DANCERS, CASSETTE, NO_SLOT, SLOT_COUNT };
enum Eq : uint8_t { BARS, PEAKS, MIRROR, VU, SCOPE, EQ_COUNT };

int slot();
int eq();
void nextSlot();  // the empty slot gives the dancers back
void nextEq();
void command(const std::string &arg);  // "eq" | "comp": the next one; "eq<n>" | "comp<n>": that one
std::string status();                  // for /status: companion, equalizer, beat, tempo

}  // namespace radio_looks
