#pragma once

#include "results.h"
#include <sqlite3.h>

namespace mac {
struct Sighting {
    Device device;
    Place place;
    int offset = 0;
    int count = 0;
    time_t first = 0;
};

class Journal {
public:
    static constexpr time_t lifetime = 7 * 24 * 60 * 60;
    Journal() = default;
    Journal(const Journal &) = delete;
    Journal &operator=(const Journal &) = delete;
    ~Journal();
    bool open(const char *path);
    bool key(uint8_t (&bytes)[32]);
    bool save(const Results &results, time_t now);
    bool expire(time_t now);
    bool erase();
    bool list(bool bluetooth, std::vector<Sighting> &out);
    bool sightings(bool bluetooth, uint64_t token, std::vector<Sighting> &out);
    bool ready() const { return db != nullptr; }
private:
    sqlite3 *db = nullptr;
    bool exec(const char *sql);
    bool read(bool bluetooth, const uint64_t *token, std::vector<Sighting> &out);
};

extern Journal journal;
bool openJournal();
}  // namespace mac
