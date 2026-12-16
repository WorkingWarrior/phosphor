#pragma once
// The banner line over a native screen (model::Banner says when): a box on the bottom of the strip with one centered
// line, in the theme's look. On LVGL's top layer. LVGL's task only.
namespace ui::components {

void bannerShow(const char *text);
void bannerHide();

}  // namespace ui::components
