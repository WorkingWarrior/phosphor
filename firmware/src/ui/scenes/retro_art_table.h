// Pictures per scene and theme, with where their effects go (RetroScene.cpp says what each number means). Measured on
// the previews in design/retro-proto/out; redo them when a picture changes.
// clang-format off
// scene              theme          picture               p                                                   c
{ RetroArt::Snow,     scenes::AMIGA,  "snow_amiga",         { 160, 120, 178, 139, 150, 0, 104, 56, 110, 25, 1 }, { rgb(255, 204, 119), rgb(255, 238, 187), rgb(204, 204, 238), rgb(119, 119, 187), rgb(238, 238, 255), rgb(153, 153, 221) } },
{ RetroArt::Snow,     scenes::C64,    "snow_c64",           { 176, 130, 200, 138, 150, 0, 120, 80, 80, 0, 1 },   { rgb(184, 199, 111), rgb(154, 103, 89), rgb(149, 149, 149), rgb(108, 108, 108), rgb(255, 255, 255), rgb(149, 149, 149) } },
{ RetroArt::Snow,     scenes::ATARI,  "snow_atari",         { 144, 128, 160, 134, 140, 1, 112, 92, 45, 0, 2 },   { rgb(252, 188, 116), rgb(236, 140, 60), rgb(170, 170, 170), rgb(110, 110, 110), rgb(236, 236, 236), rgb(236, 236, 236) } },

{ RetroArt::Fire,     scenes::AMIGA,  "fire_amiga",         { 255, 60, 345, 122, 0, 0, 160, 20, 440, 172 },      { rgb(255, 221, 119), rgb(255, 136, 34), rgb(187, 51, 17), rgb(255, 170, 85) } },
{ RetroArt::Fire,     scenes::C64,    "fire_c64",           { 205, 82, 285, 122, 200, 30 },                      { rgb(184, 199, 111), rgb(154, 103, 89), rgb(104, 55, 43) } },
{ RetroArt::Fire,     scenes::ATARI,  "fire_atari",         { 195, 80, 318, 118 },                               { rgb(252, 224, 140), rgb(252, 144, 72), rgb(200, 72, 24) } },

{ RetroArt::Sea,      scenes::AMIGA,  "sea_amiga",          { 178, 30, 95, 150, 150, 168 },                      { rgb(255, 238, 170), rgb(221, 221, 255) } },
{ RetroArt::Sea,      scenes::C64,    "sea_c64",            { 150, 36, 90, 140, 140, 165 },                      { rgb(184, 199, 111), rgb(255, 255, 255) } },
{ RetroArt::Sea,      scenes::ATARI,  "sea_atari",          { 172, 57, 108, 148, 148, 165 },                     { rgb(252, 224, 140), rgb(236, 236, 236) } },

{ RetroArt::Aquarium, scenes::AMIGA,  "tank_amiga",         { 0, 10 },                                           { rgb(119, 187, 238) } },
{ RetroArt::Aquarium, scenes::C64,    "tank_c64",           { 0, 8 },                                            { 0 } },
{ RetroArt::Aquarium, scenes::ATARI,  "tank_atari",         { 0, 8 },                                            { 0 } },
{ RetroArt::World, scenes::AMIGA, "world_amiga", {}, {} },
{ RetroArt::World, scenes::C64, "world_c64", {}, {} },
{ RetroArt::World, scenes::ATARI, "world_atari", {}, {} },
// clang-format on
