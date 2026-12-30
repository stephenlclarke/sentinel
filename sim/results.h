#pragma once

#include "scanner.h"
#include <array>
#include <string>
#include <vector>
#include <ctime>

namespace mac {

struct Device {
    uint64_t token;
    std::string name;
    int rssi;
    unsigned channel;
    std::string info{};
    time_t seen = 0;
};

using Devices = std::vector<Device>;
struct Place {
    double latitude = 0, longitude = 0;
    int accuracy = -1;
};
struct Results {
    Devices ble, wifi;
    const char *bleIssue = nullptr;
    const char *wifiIssue = nullptr;
    Place place;
};

inline void add(watch::Signals &signals, Devices &devices, Device device) {
    for (auto &seen : devices) {
        if (seen.token != device.token) continue;
        if (!device.name.empty()) seen.name = device.name;
        if (device.rssi < 0) seen.rssi = device.rssi;
        return;
    }
    signals.add(device.token);
    // The board-sized comparison window is bounded; the Mac journal is not.
    devices.push_back(std::move(device));
}

struct History {
    std::array<char, 4> marks{};
    int hits = 0;
};

inline History history(const watch::Journey &journey, bool bluetooth, uint64_t token) {
    History result;
    for (size_t i = 0; i < 3; ++i) {
        const auto *signals = journey.signals(i, bluetooth);
        if (!signals) result.marks[i] = '-';
        else if (!signals->available) result.marks[i] = '?';
        else if (!signals->contains(token)) result.marks[i] = '.';
        else {
            result.marks[i] = char('1' + i);
            ++result.hits;
        }
    }
    return result;
}

void initResults(bool live);
void openMap(bool ble, uint64_t token);
void updateResults(watch::Scanner &scanner, Results &latest);
bool viewingResults();

bool start();
watch::Phase poll(watch::Stop &sample, Results &latest);
void forget();
void resetKey();
const char *notice();
}  // namespace mac
