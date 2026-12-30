#if os(macOS)
import Foundation
import SQLite3

enum MacJournal {
    static let file = URL.applicationSupportDirectory.appending(path: "Sentinel/sightings.sqlite")

    static func lastClear() throws -> Date {
        guard FileManager.default.fileExists(atPath: file.path) else { return .distantPast }
        var db: OpaquePointer?
        defer { sqlite3_close(db) }
        guard sqlite3_open_v2(file.path, &db, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOFOLLOW, nil) == SQLITE_OK
        else { throw CocoaError(.fileReadNoPermission) }
        var row: OpaquePointer?
        defer { sqlite3_finalize(row) }
        guard sqlite3_prepare_v2(db, "SELECT stamp FROM reset", -1, &row, nil) == SQLITE_OK,
              sqlite3_step(row) == SQLITE_ROW else { return .distantPast }
        return Date(timeIntervalSince1970: sqlite3_column_double(row, 0))
    }

    static func read(at now: Date, from url: URL = file) throws -> [Scan] {
        if !FileManager.default.fileExists(atPath: url.path) { return [] }
        var db: OpaquePointer?
        let flags = SQLITE_OPEN_READONLY | SQLITE_OPEN_NOFOLLOW
        defer { sqlite3_close(db) }
        guard sqlite3_open_v2(url.path, &db, flags, nil) == SQLITE_OK else { throw CocoaError(.fileReadNoPermission) }
        sqlite3_busy_timeout(db, 500)
        let sql = """
            SELECT ble,token,seen,offset,name,rssi,channel,info,lat,lon,accuracy
            FROM log WHERE seen > ? ORDER BY seen,rowid
            """
        var row: OpaquePointer?
        defer { sqlite3_finalize(row) }
        guard sqlite3_prepare_v2(db, sql, -1, &row, nil) == SQLITE_OK else { throw CocoaError(.fileReadCorruptFile) }
        sqlite3_bind_double(row, 1, now.timeIntervalSince1970 - Scan.lifetime)
        func int(_ i: Int32) -> Int { Int(sqlite3_column_int64(row, i)) }
        func text(_ i: Int32) -> String { sqlite3_column_text(row, i).map { String(cString: $0) } ?? "" }
        var scans: [Scan] = []
        var result = sqlite3_step(row)
        while result == SQLITE_ROW {
            let signal = Signal(token: UInt64(bitPattern: sqlite3_column_int64(row, 1)),
                                ble: int(0) != 0, name: text(4), strength: int(5), channel: int(6), details: text(7))
            let date = Date(timeIntervalSince1970: Double(int(2)))
            if scans.last?.date != date {
                let fix = Fix(sqlite3_column_double(row, 8), sqlite3_column_double(row, 9), Double(int(10)))
                scans.append(Scan(id: "mac-\(int(2))-\(signal.key)", source: "Mac", date: date,
                                  offset: int(3), location: fix, signals: []))
            }
            scans[scans.count - 1].signals.append(signal)
            result = sqlite3_step(row)
        }
        guard result == SQLITE_DONE else { throw CocoaError(.fileReadUnknown) }
        return scans
    }
}
#endif
