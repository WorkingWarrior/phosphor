#pragma once
#include <stdint.h>
#include <string>

// Strings come from the clock's existing locale and 12/24-hour helpers.
struct ClockFace {
  std::string time, date, long_date, alarm;
  bool alarm_lit, ringing;
  bool cursor;
  int battery;
  bool charging;
  std::string weekday, short_weekday, calendar_date, period, alarm_time;
  bool alarm_on;
  int second;
  std::string update;  // newer release tag ("v1.2.0") or empty: a small notice
};
void ClockFaces_Draw(const ClockFace &face);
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
struct WeatherFace {
  WeatherNow weather;
  Sky sky;
  bool day;
  std::string condition, humidity, wind;
  std::string days[3];
};
void RadioFaces_Draw(const RadioFaceData &face);
void RadioFaces_Border();
void WeatherFaces_Draw(const WeatherFace &face);
void MachineLabel(const std::string &s, int x, int y, uint16_t color, bool shadow = false);
void MachinePanel(int x, int y, int w, int h);
void MachineShade(int x, int y, int w, int h);
void MachineTemperature(const std::string &s, int x, int y, bool amiga, bool atari);

void MachineReading(const std::string &s, int x, int y, int w, uint16_t color, bool scroll = true, bool outline = false);

std::string MachineFit(const std::string &s, int cells);
int MachineTextWidth(const std::string &s);
// A font row for the big digits: the 0 loses its slash (rows 2..5 become row 1), it reads as an O-shaped zero.
uint8_t MachineGlyphRow(const uint8_t *rows, uint32_t ch, int r);
int MachineBlockText(const std::string &s, int x, int y, bool draw = true);

void MachineWashText(const std::string &s, int x, int y, uint16_t colorOverride = 0);
