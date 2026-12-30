#pragma once
// The pages' pictures in the machine themes: the clock's moving world, the radio's backdrop and companion, the weather
// sky, the timer's machine and rocket, the blackjack dealer. Each theme's choice is made here, so the screens
// (ui/screens) stay theme-free. Their inputs are model::pages'. LVGL's task only.
#include <cstdint>

#include "../screens/blackjack_screen.h"
#include "../screens/radio_screen.h"
#include "../screens/weather_screen.h"

namespace scenes {

// The clock's picture: the machine themes' moving world, nullptr for the theme's surface (the VFD, the C64).
const uint16_t *clockArt();
uint32_t clockFrameMs();  // the clock's redraw period the theme asks for, 0 = the page's default
void radioArt(bool fresh, ui::screens::RadioArt &art);  // fresh: the canvas may hold another page
void weatherArt(bool fresh, ui::screens::WeatherArt &art);
// The timer's picture: the theme's machine and the rocket, redrawn only when it can have changed (fresh, a theme
// switch, the launch running).
const uint16_t *timerArt(bool fresh, bool &changed);
// The dealer's pose from the asset pack (dealer_<pose>_<theme>); no asset pack: no dealer (a.pal stays null).
void dealerArt(int pose, ui::screens::BlackjackArt &a);

}  // namespace scenes
