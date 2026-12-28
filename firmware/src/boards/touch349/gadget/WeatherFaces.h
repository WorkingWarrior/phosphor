#pragma once
#include <stdint.h>
#include "../../../app/weather/Weather.h"

// The machines' weather sky (picture and the moving rain, snow, fog or storm) into the canvas; returns the canvas.
// Redraws only when fresh, when the sky, day or theme changed, or while it moves; changed says whether it did.
const uint16_t *WeatherFaces_Art(Sky sky, bool day, bool fresh, bool &changed);
