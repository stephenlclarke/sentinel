#include "journey.h"

#include <cassert>
#include <cstdio>

using namespace watch;

int main() {
    Journey journey;
    assert(!journey.summary().stops && !journey.wait(0));
    Stop stop;
    for (int i = 0; i < 2000; ++i) stop.ble.add(42);
    assert(stop.ble.count == 1 && !stop.ble.truncated);
    stop.wifi.add(32);
    assert(journey.record(stop, 0));
    assert(journey.wait(0) == minGap && journey.wait(minGap - 1) == 1);
    assert(!journey.record(stop, minGap - 1));
    assert(journey.summary().stops == 1);
    assert(journey.record(stop, minGap));
    assert(journey.summary().repeatBle == 0);

    Stop other;
    other.ble.add(42);
    other.ble.add(32);  // Same token in another radio must not match.
    other.wifi.add(15);
    assert(journey.record(other, 2 * minGap));
    auto r = journey.summary();
    assert(r.stops == 3 && r.ble == 2 && r.wifi == 1);
    assert(r.repeatBle == 1 && r.repeatWifi == 0);
    assert(journey.record(other, 3 * minGap));
    assert(journey.summary().repeatWifi == 0);
    assert(journey.record(other, 4 * minGap));
    r = journey.summary();
    assert(r.repeatWifi == 1 && r.repeatBle == 2);
    assert(journey.record({}, 5 * minGap));
    assert(!journey.summary().repeatBle && !journey.summary().repeatWifi);
    journey.clear();
    assert(!journey.summary().stops && !journey.wait(5 * minGap));

    for (size_t i = 0; i <= Signals::capacity; ++i) stop.wifi.add(i);
    assert(stop.wifi.count == Signals::capacity && stop.wifi.truncated);
    assert(journey.record(stop, 0));
    stop.clear();
    assert(!stop.ble.count && !stop.wifi.count && !stop.wifi.truncated);
    assert(!stop.ble.tokens[0] && !stop.wifi.tokens[Signals::capacity - 1]);
    assert(journey.summary().limited);
    assert(journey.record(other, minGap));
    assert(journey.record(other, maxSpan));
    assert(journey.summary().repeatBle == 1);
    journey.expire(maxSpan + 1);
    assert(journey.summary().stops == 2 && !journey.summary().limited);
    assert(journey.summary().repeatBle == 0);
    journey.expire(2 * maxSpan + 1);
    assert(!journey.summary().stops);

    assert(journey.record(other, UINT32_MAX - 10));
    assert(journey.wait(0) == minGap - 11);
    assert(journey.record(other, minGap));
    assert(journey.record(other, maxSpan));
    assert(journey.summary().stops == 2);
    std::puts("Journey checks passed");
}
