#ifdef BOARD_TOUCH349

#include "theme_def.h"
#include "../scenes/look.h"

namespace ui::theme {

namespace {
Id cur = Id::Vfd;
}

void use(Id id, bool natural)
{
  cur = (int)id < COUNT ? id : Id::Vfd;
  scenes::setLook(cur, natural);
}

Id inUse() { return cur; }

}  // namespace ui::theme

#endif
