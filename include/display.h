#pragma once

#include "journey.h"

namespace watch {

constexpr int width = 536;
constexpr int height = 240;
enum class Phase { Ready, Bluetooth, Wifi, Failed, Offline };
enum class Action { None, Scan, Clear };

void initDisplay(bool demo);
Action takeAction();
void draw(const Summary &result, Phase phase, uint32_t wait, const char *power,
          const char *notice = nullptr);

}  // namespace watch
