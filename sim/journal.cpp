#include "journal.h"
#include <cstring>
#include <memory>
#include <sys/stat.h>

namespace mac {
Journal journal;

namespace {
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

Statement prepare(sqlite3 *db, const char *query) {
    sqlite3_stmt *stmt = nullptr;
    if (db) sqlite3_prepare_v2(db, query, -1, &stmt, nullptr);
    return Statement(stmt, sqlite3_finalize);
}

bool insert(sqlite3_stmt *stmt, bool bluetooth, const Device &device, Place place, time_t now) {
    const auto stamp = device.seen ? device.seen : now;
    tm local{};
    if (!localtime_r(&stamp, &local)) return false;
    sqlite3_reset(stmt);
    sqlite3_bind_int(stmt, 1, bluetooth);
    sqlite3_bind_int64(stmt, 2, device.token);
    sqlite3_bind_int64(stmt, 3, stamp);
    sqlite3_bind_int(stmt, 4, int(local.tm_gmtoff));
    sqlite3_bind_text(stmt, 5, device.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 6, device.rssi);
    sqlite3_bind_int(stmt, 7, device.channel);
    sqlite3_bind_text(stmt, 8, device.info.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 9, place.latitude);
    sqlite3_bind_double(stmt, 10, place.longitude);
    sqlite3_bind_int(stmt, 11, place.accuracy);
    return sqlite3_step(stmt) == SQLITE_DONE;
}
}  // namespace

Journal::~Journal() { sqlite3_close(db); }

bool Journal::exec(const char *sql) {
    return db && sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

bool Journal::open(const char *path) {
    if (db) return false;
    const int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOFOLLOW;
    if (sqlite3_open_v2(path, &db, flags, nullptr) == SQLITE_OK &&
        (std::strcmp(path, ":memory:") == 0 || chmod(path, 0600) == 0) &&
        exec("PRAGMA secure_delete=ON; PRAGMA temp_store=MEMORY; PRAGMA journal_mode=DELETE;"
             "CREATE TABLE IF NOT EXISTS session(id INTEGER PRIMARY KEY, secret BLOB NOT NULL);"
             "CREATE TABLE IF NOT EXISTS reset(stamp INTEGER NOT NULL);"
             "CREATE TABLE IF NOT EXISTS log(ble INTEGER, token INTEGER, seen INTEGER, offset INTEGER,"
             "name TEXT, rssi INTEGER, channel INTEGER, info TEXT, lat REAL, lon REAL, accuracy INTEGER);"
             "CREATE INDEX IF NOT EXISTS lookup ON log(ble,token,seen);"
             "CREATE INDEX IF NOT EXISTS expiry ON log(seen);")) return true;
    sqlite3_close(db);
    db = nullptr;
    return false;
}

bool Journal::key(uint8_t (&bytes)[32]) {
    if (!exec("INSERT OR IGNORE INTO session VALUES(1, randomblob(32))")) return false;
    auto stmt = prepare(db, "SELECT secret FROM session WHERE id=1");
    if (!stmt || sqlite3_step(stmt.get()) != SQLITE_ROW || sqlite3_column_bytes(stmt.get(), 0) != 32)
        return false;
    std::memcpy(bytes, sqlite3_column_blob(stmt.get(), 0), 32);
    return true;
}

bool Journal::save(const Results &results, time_t now) {
    if (!expire(now) || !exec("BEGIN IMMEDIATE")) return false;
    auto stmt = prepare(db, "INSERT INTO log VALUES(?,?,?,?,?,?,?,?,?,?,?)");
    bool ok = bool(stmt);
    for (const auto &device : results.ble)
        ok = ok && insert(stmt.get(), true, device, results.place, now);
    for (const auto &device : results.wifi)
        ok = ok && insert(stmt.get(), false, device, results.place, now);
    if (ok && exec("COMMIT")) return true;
    exec("ROLLBACK");
    return false;
}

bool Journal::expire(time_t now) {
    auto stmt = prepare(db, "DELETE FROM log WHERE seen <= ?");
    if (!stmt) return false;
    sqlite3_bind_int64(stmt.get(), 1, now - lifetime);
    return sqlite3_step(stmt.get()) == SQLITE_DONE;
}

bool Journal::erase() {
    if (!exec("BEGIN IMMEDIATE")) return false;
    if (exec("DELETE FROM log; DELETE FROM session; DELETE FROM reset;"
             "INSERT INTO reset VALUES(strftime('%s','now')); COMMIT")) return true;
    exec("ROLLBACK");
    return false;
}

bool Journal::list(bool bluetooth, std::vector<Sighting> &out) {
    return read(bluetooth, nullptr, out);
}

bool Journal::sightings(bool bluetooth, uint64_t token, std::vector<Sighting> &out) {
    return read(bluetooth, &token, out);
}

bool Journal::read(bool bluetooth, const uint64_t *token, std::vector<Sighting> &out) {
    out.clear();
    // Use the latest inserted observation for each device, even with equal timestamps.
    auto stmt = prepare(db, token ?
        "SELECT token,name,rssi,channel,info,seen,offset,lat,lon,accuracy,1,seen FROM log "
        "WHERE ble=? AND token=? ORDER BY seen DESC,rowid DESC" :
        "SELECT l.token,l.name,l.rssi,l.channel,l.info,l.seen,l.offset,l.lat,l.lon,l.accuracy,"
        "g.total,g.first FROM log l JOIN (SELECT MAX(rowid) AS latest,COUNT(*) AS total,"
        "MIN(seen) AS first FROM log WHERE ble=? GROUP BY token) g ON l.rowid=g.latest "
        "ORDER BY l.seen DESC,l.rssi DESC");
    if (!stmt) return false;
    auto *s = stmt.get();
    sqlite3_bind_int(s, 1, bluetooth);
    if (token) sqlite3_bind_int64(s, 2, *token);
    int status;
    while ((status = sqlite3_step(s)) == SQLITE_ROW) {
        const auto *name = reinterpret_cast<const char *>(sqlite3_column_text(s, 1));
        const auto *info = reinterpret_cast<const char *>(sqlite3_column_text(s, 4));
        Device device{uint64_t(sqlite3_column_int64(s, 0)), name ? name : "", sqlite3_column_int(s, 2),
                      unsigned(sqlite3_column_int(s, 3)), info ? info : "", sqlite3_column_int64(s, 5)};
        Place place{sqlite3_column_double(s, 7), sqlite3_column_double(s, 8), sqlite3_column_int(s, 9)};
        out.push_back({std::move(device), place, sqlite3_column_int(s, 6), sqlite3_column_int(s, 10),
                       sqlite3_column_int64(s, 11)});
    }
    return status == SQLITE_DONE;
}
}  // namespace mac
