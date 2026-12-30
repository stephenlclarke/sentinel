#pragma once

#include <cstddef>
#include <cstdint>
#include <algorithm>

namespace watch {

constexpr uint32_t minGap = 120;
constexpr uint32_t maxSpan = 45 * 60;

// Tokens come from a per-journey keyed digest. Never retain names or addresses.
struct Signals {
    static constexpr size_t capacity = 192;
    uint64_t tokens[capacity]{};
    size_t count = 0;
    bool truncated = false;

    void clear() {
        std::fill_n(tokens, count, uint64_t{0});
        count = 0;
        truncated = false;
    }

    bool contains(uint64_t token) const {
        for (size_t i = 0; i < count; ++i) {
            if (tokens[i] == token) return true;
        }
        return false;
    }

    void add(uint64_t token) {
        if (contains(token)) return;
        if (count == capacity) {
            truncated = true;
            return;
        }
        tokens[count++] = token;
    }

    size_t common(const Signals &a, const Signals &b) const {
        size_t result = 0;
        for (size_t i = 0; i < count; ++i) {
            if (a.contains(tokens[i]) && b.contains(tokens[i])) ++result;
        }
        return result;
    }
};

struct Stop {
    Signals ble;
    Signals wifi;
    uint32_t time = 0;

    void clear() {
        ble.clear();
        wifi.clear();
        time = 0;
    }
};

struct Summary {
    size_t stops = 0;
    size_t ble = 0;
    size_t wifi = 0;
    size_t repeatBle = 0;
    size_t repeatWifi = 0;
    bool limited = false;
};

class Journey {
public:
    bool empty() const { return used == 0; }

    void expire(uint32_t now) {
        while (used && now - stops[0].time > maxSpan) dropOldest();
    }

    uint32_t wait(uint32_t now) const {
        if (!used) return 0;
        const uint32_t age = now - stops[used - 1].time;
        return age < minGap ? minGap - age : 0;
    }

    bool record(const Stop &sample, uint32_t now) {
        expire(now);
        if (wait(now)) return false;
        if (used == 3) dropOldest();
        stops[used] = sample;
        stops[used++].time = now;
        return true;
    }

    Summary summary() const {
        Summary result;
        if (!used) return result;
        result.stops = used;
        const Stop &last = stops[used - 1];
        result.ble = last.ble.count;
        result.wifi = last.wifi.count;
        for (size_t i = 0; i < used; ++i) {
            result.limited |= stops[i].ble.truncated || stops[i].wifi.truncated;
        }
        if (used == 3) {
            result.repeatBle = last.ble.common(stops[0].ble, stops[1].ble);
            result.repeatWifi = last.wifi.common(stops[0].wifi, stops[1].wifi);
        }
        return result;
    }

    void clear() {
        while (used) dropOldest();
    }

private:
    Stop stops[3]{};
    size_t used = 0;

    void dropOldest() {
        for (size_t i = 1; i < used; ++i) stops[i - 1] = stops[i];
        stops[--used].clear();
    }
};

}  // namespace watch
