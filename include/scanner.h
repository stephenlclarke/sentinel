#pragma once

#include "display.h"

namespace watch {

// Implemented by the board, Mac radios or test fixtures.
namespace radio {
bool start();
Phase poll(Stop &sample);
void forget();
}

class Scanner {
public:
    void offline() { phase = Phase::Offline; }

    void tick(uint32_t now, Action action) {
        journey.expire(now);
        if (busy()) {
            phase = radio::poll(sample);
            if (!busy()) {
                // A failed attempt never replaces a completed stop.
                if (phase == Phase::Ready) journey.record(sample, now);
                sample.clear();
            }
        } else if (action == Action::Clear) {
            journey.clear();
            if (phase != Phase::Offline) phase = Phase::Ready;
        } else if (action == Action::Scan && !journey.wait(now) && phase != Phase::Offline) {
            phase = radio::start() ? Phase::Bluetooth : Phase::Failed;
        }
        if (!busy() && journey.empty()) radio::forget();
    }

    bool busy() const { return phase == Phase::Bluetooth || phase == Phase::Wifi; }

    void render(uint32_t now, const char *power, const char *notice = nullptr) const {
        draw(journey.summary(), phase, journey.wait(now), power, notice);
    }

    Journey journey;
    Phase phase = Phase::Ready;

private:
    Stop sample;
};

}  // namespace watch
