#pragma once
#include <stdint.h>
#include <string>

// One line of text in a box over the bottom of the page, in the current theme's font and colors (hints, prompts).
void ClockFaces_Banner(const std::string &line);

#include "Weather.h"
struct RadioFaceData {
  std::string channel, genre, station, line, time, volume_label;
  std::string genres[7];
  int group, groups, volume;
  bool playing, show_volume, failed;
  int station_index, station_count;
};
void RadioFaces_Draw(const RadioFaceData &face);
void RadioFaces_Border();
// The machines' weather sky (picture and the moving rain, snow, fog or storm) into the canvas; returns the canvas.
// Redraws only when fresh, when the sky, day or theme changed, or while it moves; changed says whether it did.
const uint16_t *WeatherFaces_Art(Sky sky, bool day, bool fresh, bool &changed);
void MachineLabel(const std::string &s, int x, int y, uint16_t color, bool shadow = false);
void MachinePanel(int x, int y, int w, int h);
void MachineTemperature(const std::string &s, int x, int y, bool amiga, bool atari);

std::string MachineFit(const std::string &s, int cells);
int MachineTextWidth(const std::string &s);
// A font row for the big digits: the 0 loses its slash (rows 2..5 become row 1), it reads as an O-shaped zero.
uint8_t MachineGlyphRow(const uint8_t *rows, uint32_t ch, int r);
int MachineBlockText(const std::string &s, int x, int y, bool draw = true);

