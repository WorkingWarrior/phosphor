#pragma once
#include <stdint.h>
#include "../../model/views.h"

namespace scenes {

// The machines' weather sky (picture and the moving rain, snow, fog or storm) into the surface; returns its pixels.
// Redraws only when fresh, when the sky, day or theme changed, or while it moves; changed says whether it did.
const uint16_t *weatherArt(model::Sky sky, bool day, bool fresh, bool &changed);

}  // namespace scenes
