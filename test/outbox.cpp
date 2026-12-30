#include "outbox.h"
#include <cassert>
#include <cstdio>

using namespace watch;

struct Disk {
    Packet blocks[2];
    bool read(size_t i, Packet &p) { p = blocks[i]; return true; }
    bool write(size_t i, const Packet &p) { blocks[i] = p; return true; }
    bool erase(size_t i) { std::memset(&blocks[i], 255, sizeof(Packet)); return true; }
};

int main(int argc, char **argv) {
    Disk disk{};
    Outbox<Disk, 2> queue(disk);
    assert(queue.open() && !queue.front());
    Stop stop;
    stop.ble.add(UINT64_MAX, -65);
    stop.wifi.add(12, -70, 11);
    assert(!queue.push(stop, 0, 1));
    assert(queue.push(stop, 1800000000, 1));
    assert(queue.push(stop, 1800000200, 2));
    assert(!queue.push(stop, 1800000400, 3));
    Outbox<Disk, 2> reboot(disk);
    assert(reboot.open() && reboot.count() == 2 && reboot.front()->id == 1);
    auto packet = *reboot.front();
    assert(packet.signals[1].channel == 11 && packet.signals[0].rssi == -65);
    if (argc == 2) {
        FILE *fp = std::fopen(argv[1], "wb");
        assert(fp && std::fwrite(&packet, sizeof packet, 1, fp) == 1);
        std::fclose(fp);
    }
    assert(!reboot.acknowledge(2) && reboot.acknowledge(1) && !reboot.acknowledge(1));
    assert(reboot.expire(1800000200 + lifetime - 1) && reboot.count() == 1);
    assert(reboot.expire(1800000200 + lifetime) && !reboot.count());
    packet.signals[1].token ^= 1;
    assert(!packet.valid());
    disk.write(1, packet);
    assert(reboot.open() && !reboot.count());
}
