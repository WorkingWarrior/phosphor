#include "input.h"

#include <cstdlib>

#include "../../model/ui_model.h"
#include "../runtime/gesture.h"
#include "../runtime/runtime.h"

namespace ui::screens {

namespace {

gesture::Tracker tracker;

model::Gesture toModel(gesture::Kind k)
{
  switch (k) {
    case gesture::Kind::LongPress: return model::Gesture::LongPress;
    case gesture::Kind::SwipeLeft: return model::Gesture::SwipeLeft;
    case gesture::Kind::SwipeRight: return model::Gesture::SwipeRight;
    case gesture::Kind::SwipeUp: return model::Gesture::SwipeUp;
    case gesture::Kind::SwipeDown: return model::Gesture::SwipeDown;
    default: return model::Gesture::Tap;
  }
}

}  // namespace

void touchDown(int x, int y, int64_t ms)
{
  tracker.down(x, y, ms);
  model::apps::touch(true, x, y);
  if (model::pages::touchDown(x, y)) tracker.markUsed();
}

void touchMove(int x, int y, int64_t ms)
{
  if (tracker.move(x, y, ms)) model::pages::gesture(model::Gesture::LongPress, tracker.x0(), tracker.y0());
}

void touchUp()
{
  model::apps::touch(false, tracker.x(), tracker.y());
  gesture::Kind k = tracker.up();
  if (k != gesture::Kind::None) model::pages::gesture(toModel(k), tracker.x0(), tracker.y0());
}

std::string injectTouch(const std::string &arg)
{
  size_t c1 = arg.find(','), c2 = c1 == std::string::npos ? c1 : arg.find(',', c1 + 1);
  if (c2 == std::string::npos) return "{\"error\":\"tap|hold|left|right|up|down|press|release,x,y\"}";
  std::string kind = arg.substr(0, c1);
  int x = atoi(arg.substr(c1 + 1, c2 - c1 - 1).c_str()), y = atoi(arg.substr(c2 + 1).c_str());
  // An unknown kind is a tap, as before stage 1.
  if (!touchInject(kind.c_str(), x, y) && !touchInject("tap", x, y)) return "{\"error\":\"touch queue full\"}";
  return "{\"ok\":true}";
}

}  // namespace ui::screens
