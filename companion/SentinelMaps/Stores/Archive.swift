import Foundation

struct Archive: Codable {
    var scans: [String: Scan] = [:]
    var cleared = Date(timeIntervalSince1970: 0)

    mutating func merge(_ incoming: [Scan], now: Date, clearedAt: Date = .distantPast) {
        cleared = max(cleared, clearedAt)
        for scan in incoming where scans[scan.id] == nil { scans[scan.id] = scan }
        scans = scans.filter { $0.value.valid(at: now, after: cleared) }
    }

    static let directory = URL.applicationSupportDirectory.appending(path: "SentinelMaps")
    static let file = directory.appending(path: "archive.json")

    static func load(from url: URL = file) throws -> Archive {
        guard FileManager.default.fileExists(atPath: url.path) else { return Archive() }
        return try JSONDecoder().decode(Archive.self, from: Data(contentsOf: url))
    }

    static func verifySaved(_ scan: Scan, at url: URL = file) throws {
        let archive = try load(from: url)
        guard let stored = archive.scans[scan.id], stored.source == scan.source,
              stored.date == scan.date, stored.signals == scan.signals else {
            throw CocoaError(.fileWriteUnknown)
        }
    }

    func write(to url: URL = file) throws {
        let folder = url.deletingLastPathComponent()
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true,
                                                attributes: [.posixPermissions: 0o700])
        var directory = folder
        var values = URLResourceValues()
        values.isExcludedFromBackup = true
        try directory.setResourceValues(values)
        try JSONEncoder().encode(self).write(to: url, options: [.atomic, .completeFileProtectionUntilFirstUserAuthentication])
    }
}
