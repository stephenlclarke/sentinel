import SwiftUI
import CloudKit

@MainActor
final class History: ObservableObject {
    @Published private(set) var devices: [Device] = []
    @Published private(set) var cloudStatus = ""
    @Published var error: String?
    @Published var cloudEnabled: Bool {
        didSet {
            UserDefaults.standard.set(cloudEnabled, forKey: "cloudEnabled")
            refresh()
        }
    }
    let demo: Bool
    private var archive = Archive()
    private var loaded = false
    private var syncing = false
    private var journalIDs = Set<String>()
    private var saved = Archive()

    init() {
        #if DEBUG
        demo = CommandLine.arguments.contains("--demo")
        #else
        demo = false
        #endif
        cloudEnabled = !demo && PrivateCloud.available && UserDefaults.standard.bool(forKey: "cloudEnabled")
        refresh()
    }

    func refresh() {
        do {
            let now = Date()
            if !loaded {
                if demo { archive.merge(Scan.demo(now: now), now: now) }
                else {
                    archive = try Archive.load()
                    saved = archive
                }
                loaded = true
            }
            var updated = archive
            #if os(macOS)
            if !demo {
                let journal = try MacJournal.read(at: now)
                updated.scans = updated.scans.filter { !journalIDs.contains($0.key) }
                journalIDs = Set(journal.map(\.id))
                updated.merge(journal, now: now, clearedAt: try MacJournal.lastClear())
            }
            #endif
            updated.merge([], now: now)
            try commit(updated)
            sync()
        } catch { self.error = "Could not read or update local history." }
    }

    func accept(_ scan: Scan) throws {
        guard loaded, !demo else { throw CocoaError(.fileWriteUnknown) }
        var updated = archive
        updated.merge([scan], now: Date())
        try commit(updated)
        if scan.valid(at: Date(), after: updated.cleared) {
            try Archive.verifySaved(scan)
        }
    }

    func deleteHistory() {
        guard loaded else { return }
        do {
            var updated = Archive()
            updated.cleared = Date()
            try commit(updated)
            sync()
        } catch { self.error = "Could not clear local history." }
    }

    private func commit(_ updated: Archive) throws {
        if !demo {
            var persistent = updated
            persistent.scans = persistent.scans.filter { !journalIDs.contains($0.key) }
            if persistent.scans != saved.scans || persistent.cleared != saved.cleared {
                try persistent.write()
                saved = persistent
            }
        }
        archive = updated
        devices = Device.group(Array(updated.scans.values))
    }

    private func sync() {
        guard cloudEnabled, !syncing else { return }
        syncing = true
        cloudStatus = "Syncing"
        let snapshot = archive
        Task {
            defer { syncing = false }
            do {
                let result = try await PrivateCloud.exchange(snapshot)
                guard cloudEnabled else { return }
                var updated = archive
                updated.merge(Array(result.scans.values), now: Date(), clearedAt: result.cleared)
                try commit(updated)
                cloudStatus = "Synced at " + Date().formatted(date: .omitted, time: .shortened)
            } catch let issue as CKError where issue.code == .permissionFailure || issue.code == .notAuthenticated {
                cloudStatus = "Check the original iCloud account"
            } catch { cloudStatus = "Sync pending. Retrying automatically." }
        }
    }
}
