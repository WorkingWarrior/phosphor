#pragma once
// The LCD backlight of the Waveshare ESP32-S3-Touch-LCD-3.49: LEDC PWM on GPIO8 (V1) or GPIO42 (V2), active low (as in
// Waveshare's demo: full duty is dark, 0 is full light). Fades run in the LEDC hardware. On V2 the LEDs are fed by a
// boost converter switched by the expander (hal/expander.h EXIO_V2_BL_EN); power() switches it. Main loop only.
// Contract: architecture/gui-lvgl/02-target-architecture.md section 4.1 (hal/backlight).
namespace hal::backlight {

// Starts dark. v2: the board revision (pin, converter).
void begin(bool v2);
// The light at pct percent of full (0 = dark), at once; stops a fade still running.
void set(int pct);
// Linear glide in the LEDC hardware from the duty it has now to to_pct. wait: return when it is done; otherwise at
// once. A new fade or set replaces one still running.
void fade(int to_pct, int ms, bool wait = false);
// V2: the converter on (the light dark first) or off (the PWM output stopped low). V1: nothing.
void power(bool on);

}  // namespace hal::backlight
