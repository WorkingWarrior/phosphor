#pragma once
// The radio's visualizer (02 6.1: "equalizer looks ... fx/visualizer, one widget, look index from NVS as today"): 14
// band bars, falling peaks, mirrored bars, two VU meters or the scope's wave, in a 198 x 94 box. A plain lv_obj that
// draws its look with LVGL's fills, lines and arcs in LV_EVENT_DRAW_MAIN (02 6.2: the surface is an object in the
// screen, it draws only in its draw callback, its state belongs to it). visualizerSet invalidates it only when what it
// shows changed, so a stopped radio costs nothing. LVGL's task only.
#include <cstdint>

#include "lvgl.h"
#include "dot_label.h"

namespace ui::fx {

constexpr int VIS_W = 198, VIS_H = 94, VIS_BANDS = 14, VIS_TRACE = 128;

enum class VisLook : uint8_t { Bars, Peaks, Mirror, Vu, Scope };

struct VisColors {
  lv_color_t lit, halo, hot, hot_glow, ghost, dim;
  bool frames;              // the VU and scope boxes (not on the 2600)
  DotLook label, label_dim; // "VU" and the channel letters
};

struct VisFrame {
  VisLook look = VisLook::Bars;
  uint8_t level[VIS_BANDS] = {}, peak[VIS_BANDS] = {};  // 0..10
  float needle[2] = {};                                  // 0..1
  int8_t trace[VIS_TRACE] = {};                          // -100..100
};

lv_obj_t *visualizer(lv_obj_t *parent, const VisColors &colors);
void visualizerSet(lv_obj_t *obj, const VisFrame &frame);

}  // namespace ui::fx
