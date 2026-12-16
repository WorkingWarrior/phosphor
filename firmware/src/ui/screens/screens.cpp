#include "screens.h"

#include "clock_screen.h"
#include "../components/banner.h"
#include "../components/brightness_overlay.h"
#include "../components/volume_overlay.h"
#include "../runtime/runtime.h"
#include "../theme/styles.h"

namespace ui::screens {

namespace {
Kind kind_ = Kind::None;
ClockScreen *clock_ = nullptr;
}  // namespace

void leave()
{
  if (clock_) {
    clockDelete(clock_);
    clock_ = nullptr;
  }
  kind_ = Kind::None;
}

void setTheme(theme::Id id)
{
  if (id == theme::currentId()) return;
  leave();
  components::brightnessHide();
  components::volumeHide();
  components::bannerHide();
  theme::apply(id);
}

bool clock(const model::ClockView &v, const uint16_t *art)
{
  lv_obj_t *layer = nativeLayer();
  if (!layer) return false;
  if (kind_ != Kind::Clock) {
    leave();
    clock_ = clockCreate(layer);
    kind_ = Kind::Clock;
  }
  clockUpdate(clock_, v, art);
  return true;
}

Kind current() { return kind_; }

}  // namespace ui::screens
