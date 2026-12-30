#include "relay.h"
#include <Arduino.h>
#include <LilyGo_AMOLED.h>
#include <esp_partition.h>
#include <mutex>
#include <ctime>

namespace {
struct Flash {
    const esp_partition_t *part = nullptr;
    bool read(size_t i, watch::Packet &packet) {
        return esp_partition_read(part, i * watch::sector, &packet, sizeof packet) == ESP_OK;
    }
    bool erase(size_t i) {
        return esp_partition_erase_range(part, i * watch::sector, watch::sector) == ESP_OK;
    }
    bool write(size_t i, const watch::Packet &packet) {
        return esp_partition_write(part, i * watch::sector, &packet, sizeof packet) == ESP_OK;
    }
};
Flash flash;
watch::Outbox<Flash> queue(flash);
std::mutex lock;
bool ready;
uint32_t clockBase, uptimeBase;
bool failed;
uint32_t uptime() { return esp_timer_get_time() / 1000000; }
uint32_t stamp() { return clockBase ? clockBase + (uptime() - uptimeBase) : 0; }

uint32_t readClock(LilyGo_Class &board) {
    if (!board.hasRTC()) return 0;
    const auto t = board.getDateTime();
    if (!t.available || t.year < 2026 || t.year > 2037 || t.month < 1 || t.month > 12 ||
        t.day < 1 || t.day > 31 || t.hour > 23 || t.minute > 59 || t.second > 59) return 0;
    tm parts{};
    parts.tm_year = t.year - 1900;
    parts.tm_mon = t.month - 1;
    parts.tm_mday = t.day;
    parts.tm_hour = t.hour;
    parts.tm_min = t.minute;
    parts.tm_sec = t.second;
    return mktime(&parts);
}

void usb(LilyGo_Class &board, const char *cmd, const char *power) {
    if (std::strncmp(cmd, "TIME ", 5) == 0 && board.hasRTC()) {
        const time_t value = strtoul(cmd + 5, nullptr, 10);
        tm t{};
        if (value < 1767225600 || value > 2145916799 || !gmtime_r(&value, &t)) return;
        board.setDateTime(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
        clockBase = readClock(board);
        uptimeBase = uptime();
        Serial.printf("TIME %lu\n", (unsigned long)clockBase);
    } else if (!std::strcmp(cmd, "STATUS")) {
        std::lock_guard<std::mutex> guard(lock);
        Serial.printf("SENTINEL 1 utc=%lu flash=%d pending=%u charger=%d mv=%u ma=%u term=%u cell=%u state=%s\n",
            (unsigned long)stamp(), ready, unsigned(queue.count()), board.BQ.isEnableCharge(),
            board.BQ.getChargeTargetVoltage(), board.BQ.getChargerConstantCurr(),
            board.BQ.getTerminationCurr(), board.BQ.getBattVoltage(), power);
    } else if (!std::strcmp(cmd, "GET")) {
        std::lock_guard<std::mutex> guard(lock);
        auto *packet = ready ? queue.front() : nullptr;
        if (packet) {
            Serial.printf("DATA %u\n", unsigned(sizeof *packet));
            Serial.write(reinterpret_cast<const uint8_t *>(packet), sizeof *packet);
        } else Serial.println(ready && !queue.count() ? "EMPTY" : "ERROR");
    } else if (!std::strncmp(cmd, "ACK ", 4)) {
        Serial.println(relay::ack(strtoull(cmd + 4, nullptr, 16)) ? "OK" : "ERROR");
    }
}
}  // namespace

namespace relay {
void begin(LilyGo_Class &board) {
    setenv("TZ", "UTC0", 1);
    tzset();
    clockBase = readClock(board);
    uptimeBase = uptime();
    pinMode(0, INPUT_PULLUP);
    flash.part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
        static_cast<esp_partition_subtype_t>(0x40), "sentinel");
    ready = flash.part && flash.part->size == 864 * watch::sector && queue.open();
    if (ready && clockBase) ready = queue.expire(clockBase);
    if (ready && queue.count()) changed();
}

void save(const watch::Stop &stop) {
    std::lock_guard<std::mutex> guard(lock);
    uint64_t nonce;
    esp_fill_random(&nonce, sizeof nonce);
    failed = !ready || !queue.push(stop, stamp(), nonce);
    if (!failed) changed();
}

size_t read(uint16_t offset, uint8_t *out, size_t length) {
    std::lock_guard<std::mutex> guard(lock);
    const auto *p = ready ? queue.front() : nullptr;
    if (!p || offset >= sizeof *p) return 0;
    length = std::min(length, sizeof *p - offset);
    std::memcpy(out, reinterpret_cast<const uint8_t *>(p) + offset, length);
    return length;
}

bool ack(uint64_t id) {
    std::lock_guard<std::mutex> guard(lock);
    return ready && queue.acknowledge(id);
}

const char *tick(LilyGo_Class &board, const char *power, bool busy) {
    static char command[48], message[55];
    static size_t used;
    static uint32_t lastExpiry;
    static bool pressed;
    while (Serial.available()) {
        const int c = Serial.read();
        if (c == '\r') continue;
        if (c == '\n') {
            command[used] = 0;
            usb(board, command, power);
            used = 0;
        } else if (used < sizeof(command) - 1 && c > 0) command[used++] = c;
    }
    const bool down = digitalRead(0) == LOW;
    if (!pressed && down && !busy) pair();
    pressed = down;
    poll();
    if (const char *link = notice()) return link;
    if (!ready) return "Storage unavailable";
    if (!clockBase) return "Clock unset - connect USB";
    if (busy) return nullptr;
    std::lock_guard<std::mutex> guard(lock);
    if (stamp() - lastExpiry >= 60) {
        lastExpiry = stamp();
        if (!queue.expire(lastExpiry)) failed = true;
    }
    if (failed) return "Stop not saved - check storage";
    if (queue.count() == 864) return "Storage full - sync now";
    if (!queue.count()) return nullptr;
    std::snprintf(message, sizeof message, "Saved offline: %u", unsigned(queue.count()));
    return message;
}
}  // namespace relay
