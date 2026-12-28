#include "scene_screen.h"

#include "../fx/dot_label.h"
#include "kit.h"

namespace ui::screens {

struct SceneScreen {
  const theme::ThemeDef *t = nullptr;  // the theme it was built for
  lv_obj_t *root = nullptr, *surface = nullptr, *corner = nullptr, *frame = nullptr;
  fx::DotLook look = {};
  bool machine = false;
  std::string text;
  int y = -1;
  uint32_t ink = 0xffffffff;
};

SceneScreen *sceneCreate(lv_obj_t *parent, const theme::ThemeDef &t, const SceneArt &art)
{
  auto *s = new SceneScreen;
  s->t = &t;
  s->machine = theme::currentId() != theme::Id::Vfd;
  s->root = box(parent, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
  s->surface = fx::pixelSurface(s->root, 0, 0, W, H, art.raster, art.ctx);
  // the legacy corner text: the VFD's 2 px font in the scene's ink; on the machines' busy pictures a black rim
  s->look = theme::textLook(t, theme::Ink::Ink, 2);
  s->look.glow = s->machine;
  s->look.glow_c = lv_color_black();
  s->look.ghost = false;
  s->corner = fx::dotLabel(s->root, s->look, "");
  if (t.border_w) {
    s->frame = box(s->root, 0, 0, W, H, lv_color_black(), LV_OPA_TRANSP);
    lv_obj_add_style(s->frame, &theme::styles().frame, 0);
  }
  return s;
}

void sceneUpdate(SceneScreen *s, const model::SceneView &v)
{
  fx::pixelSurfaceChanged(s->surface);
  if (s->frame) show(s->frame, v.frame);
  show(s->corner, !v.corner.empty());
  if (v.corner.empty()) return;
  if (v.corner_ink != s->ink) {
    s->ink = v.corner_ink;
    fx::dotLabelInk(s->corner, C(v.corner_ink), s->look.glow, s->look.glow_c);
  }
  if (v.corner != s->text || v.corner_y != s->y) {
    s->text = v.corner;
    s->y = v.corner_y;
    fx::dotLabelText(s->corner, v.corner.c_str());
    // right-aligned like the legacy text (its cells start at y; a dot font line starts two pitches above them)
    lv_obj_set_pos(s->corner, W - 12 - fx::dotTextWidth(s->look, v.corner.c_str()), v.corner_y - 2 * s->look.p);
  }
}

void sceneDelete(SceneScreen *s)
{
  if (!s) return;
  lv_obj_delete(s->root);
  delete s;
}

}  // namespace ui::screens
