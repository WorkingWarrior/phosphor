#pragma once
#include <stdint.h>
#include <string>

// Fixed cells keep weather and timer aligned with the VFD layout.
void MachineDigits_Draw(const std::string &s, int x, int y, int cellWidth, int height, int gap, bool hot = false);
