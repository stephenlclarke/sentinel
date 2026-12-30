#pragma once

#include "journey.h"
#include <cstring>

namespace watch {
constexpr uint32_t sector = 4096;
constexpr uint32_t lifetime = 7 * 86400;

// A stop occupies one independently erasable sector. All fields are little endian.
struct __attribute__((packed)) Reading {
    uint64_t token;
    int8_t rssi;
    uint8_t channel;
};

struct __attribute__((packed)) Packet {
    uint32_t format;
    uint32_t utc;
    uint64_t id;
    uint16_t ble, wifi;
    uint32_t limited;
    Reading signals[Signals::capacity * 2];
    uint32_t checksum;

    uint32_t crc() const {
        auto *p = reinterpret_cast<const uint8_t *>(this);
        uint32_t value = ~0u;
        for (size_t i = 0; i < offsetof(Packet, checksum); ++i) {
            value ^= p[i];
            for (int bit = 0; bit < 8; ++bit)
                value = value & 1 ? (value >> 1) ^ 0xedb88320u : value >> 1;
        }
        return ~value;
    }

    void pack(const Stop &stop, uint32_t stamp, uint64_t nonce) {
        std::memset(this, 0, sizeof *this);
        format = 0x31544e53;
        utc = stamp;
        id = nonce;
        ble = stop.ble.count;
        wifi = stop.wifi.count;
        limited = stop.ble.truncated || stop.wifi.truncated;
        size_t pos = 0;
        for (auto *group : {&stop.ble, &stop.wifi})
            for (size_t i = 0; i < group->count; ++i)
                signals[pos++] = {group->tokens[i], group->strength[i], group->channel[i]};
        checksum = crc();
    }

    bool valid() const {
        return format == 0x31544e53 && utc && id && ble <= Signals::capacity &&
            wifi <= Signals::capacity && checksum == crc();
    }
};
static_assert(sizeof(Packet) == 3868 && sizeof(Packet) < sector, "Unexpected packet size");

template<class Flash, size_t slots = 864>
class Outbox {
    Flash &flash;
    uint32_t dates[slots]{};
    size_t next = 0, used = 0;
    Packet buffer{};

    size_t oldest() const {
        size_t first = slots;
        for (size_t i = 0; i < slots; ++i) {
            if (dates[i] && (first == slots || dates[i] < dates[first])) first = i;
        }
        return first;
    }

    bool remove(size_t i) {
        if (!flash.erase(i)) return false;
        dates[i] = 0;
        --used;
        return true;
    }

public:
    explicit Outbox(Flash &storage) : flash(storage) {}

    bool open() {
        used = 0;
        uint32_t newest = 0;
        for (size_t i = 0; i < slots; ++i) {
            if (!flash.read(i, buffer)) return false;
            dates[i] = 0;
            if (buffer.format == UINT32_MAX || !buffer.valid()) continue;
            dates[i] = buffer.utc;
            if (dates[i] >= newest) {
                newest = dates[i];
                next = (i + 1) % slots;
            }
            ++used;
        }
        return true;
    }

    bool expire(uint32_t now) {
        for (size_t i = 0; i < slots; ++i)
            if (dates[i] && now >= dates[i] && now - dates[i] >= lifetime && !remove(i)) return false;
        return true;
    }

    bool push(const Stop &stop, uint32_t utc, uint64_t nonce) {
        if (!utc || !nonce || !expire(utc) || used == slots) return false;
        while (dates[next]) next = (next + 1) % slots;
        buffer.pack(stop, utc, nonce);
        if (!flash.erase(next) || !flash.write(next, buffer) || !flash.read(next, buffer) ||
            !buffer.valid() || buffer.id != nonce) return false;
        dates[next] = utc;
        next = (next + 1) % slots;
        ++used;
        return true;
    }

    size_t count() const { return used; }

    const Packet *front() {
        size_t i = oldest();
        return i != slots && flash.read(i, buffer) && buffer.valid() ? &buffer : nullptr;
    }

    bool acknowledge(uint64_t nonce) {
        const Packet *item = front();
        return item && item->id == nonce && remove(oldest());
    }
};
}  // namespace watch
