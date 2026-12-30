#include "journal.h"
#include <cassert>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

using namespace mac;

int main() {
    char path[] = "journal-test.XXXXXX";
    const int fd = mkstemp(path);
    assert(fd >= 0);
    close(fd);
    const auto now = std::time(nullptr);
    uint8_t original[32], other[32];
    std::vector<Sighting> rows;
    {
        Journal db;
        assert(db.open(path) && db.key(original));
        struct stat st{};
        assert(!stat(path, &st) && (st.st_mode & 0777) == 0600);
        watch::Stop stop;
        Results r;
        add(stop.ble, r.ble, {42, "", -75, 0});
        add(stop.ble, r.ble, {42, "Test's headset", -55, 0});
        add(stop.ble, r.ble, {43, "Test's headset", -67, 0});
        add(stop.wifi, r.wifi, {42, "Test network", -54, 6, "2.4 GHz"});
        assert(stop.ble.count == 2 && r.ble.size() == 2 && r.ble[0].rssi == -55);
        assert(db.save(r, now));
        r = {};
        r.place = {51.507, -0.128, 120};
        r.ble.push_back({42, "Headset", -51, 0});
        assert(db.save(r, now + 120));
    }
    Journal db;
    assert(db.open(path) && db.key(other) && !std::memcmp(original, other, 32));
    assert(db.list(true, rows) && rows.size() == 2);
    assert(rows[0].count == 2 && rows[0].first == now && rows[0].device.name == "Headset");
    assert(db.sightings(true, 42, rows) && rows.size() == 2);
    assert(rows.front().place.accuracy == 120 && rows.front().place.longitude == -0.128);
    assert(rows.back().place.accuracy == -1 && rows.back().device.name == "Test's headset");
    assert(db.expire(now + Journal::lifetime - 1));
    assert(db.list(false, rows) && rows.size() == 1 && rows[0].device.channel == 6);
    assert(db.expire(now + Journal::lifetime));
    assert(db.list(false, rows) && rows.empty());
    assert(db.list(true, rows) && rows.size() == 1 && rows[0].count == 1);
    assert(db.erase() && db.key(other) && std::memcmp(original, other, 32));
    assert(db.list(true, rows) && rows.empty());
    assert(unlink(path) == 0);

    watch::Journey trip;
    watch::Stop incomplete;
    incomplete.wifi.available = false;
    incomplete.ble.add(99);
    for (int i = 0; i < 3; ++i) assert(trip.record(incomplete, i * 120));
    const auto result = trip.summary();
    assert(result.repeatBle == 1 && result.bleCompared && !result.wifiCompared);
    assert(history(trip, true, 99).hits == 3 && history(trip, false, 99).marks[0] == '?');
    Devices crowded;
    watch::Signals signals;
    for (unsigned i = 0; i < 200; ++i) add(signals, crowded, {i, "Example", -63, 0});
    assert(signals.truncated && signals.count == 192 && crowded.size() == 200);
}
