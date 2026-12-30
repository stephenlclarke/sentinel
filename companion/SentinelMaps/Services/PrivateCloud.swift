import CloudKit
import Foundation

enum PrivateCloud {
    #if CLOUD_SYNC
    static let available = true
    #else
    static let available = false
    #endif

    static func exchange(_ local: Archive) async throws -> Archive {
        let container = CKContainer(identifier: "iCloud.io.github.stephenlclarke.sentinel.maps")
        guard try await container.accountStatus() == .available else { throw CKError(.notAuthenticated) }
        let user = try await container.userRecordID().recordName
        let defaults = UserDefaults.standard
        if let owner = defaults.string(forKey: "cloudOwner"), owner != user {
            throw CKError(.permissionFailure)
        }
        defaults.set(user, forKey: "cloudOwner")
        let db = container.privateCloudDatabase
        let zone = CKRecordZone(zoneName: "SentinelScans")
        _ = try await db.save(zone)
        var token: CKServerChangeToken?
        var all: [String: CKRecord] = [:]
        // A complete seven-day snapshot avoids needing a separate change index on the watch.
        while true {
            let page = try await db.recordZoneChanges(inZoneWith: zone.zoneID, since: token)
            for (id, result) in page.modificationResultsByID { all[id.recordName] = try result.get().record }
            for deletion in page.deletions { all[deletion.recordID.recordName] = nil }
            token = page.changeToken
            if !page.moreComing { break }
        }
        let clear = all.removeValue(forKey: "cleared") ?? CKRecord(recordType: "Reset",
            recordID: CKRecord.ID(recordName: "cleared", zoneID: zone.zoneID))
        let remoteClear = clear["stamp"] as? Date ?? Date(timeIntervalSince1970: 0)
        var merged = local
        let remote = try all.values.compactMap { record -> Scan? in
            guard let data = record["scan"] as? Data else { return nil }
            return try JSONDecoder().decode(Scan.self, from: data)
        }
        merged.merge(remote, now: Date(), clearedAt: remoteClear)
        var save: [CKRecord] = []
        if merged.cleared > remoteClear {
            clear["stamp"] = merged.cleared
            save.append(clear)
        }
        for scan in merged.scans.values where all[scan.id] == nil {
            let record = CKRecord(recordType: "Stop", recordID: CKRecord.ID(recordName: scan.id, zoneID: zone.zoneID))
            record["scan"] = try JSONEncoder().encode(scan)
            save.append(record)
        }
        var remove = remote.filter { merged.scans[$0.id] == nil }.map { CKRecord.ID(recordName: $0.id, zoneID: zone.zoneID) }
        while !save.isEmpty || !remove.isEmpty {
            try Task.checkCancellation()
            let writes = Array(save.prefix(40)), deletes = Array(remove.prefix(100))
            let changes = try await db.modifyRecords(saving: writes, deleting: deletes,
                                                     savePolicy: .ifServerRecordUnchanged, atomically: true)
            for result in changes.saveResults.values { _ = try result.get() }
            for result in changes.deleteResults.values { _ = try result.get() }
            save.removeFirst(writes.count)
            remove.removeFirst(deletes.count)
        }
        return merged
    }
}
