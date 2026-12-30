import Foundation

@main
struct Checks {
    static func main() throws {
        let path = URL(fileURLWithPath: CommandLine.arguments[1])
        let now = Date(timeIntervalSince1970: 1800000005)
        var bytes = try Data(contentsOf: path)
        let packet = try BoardPacket(bytes, now: now)
        precondition(packet.nonce == 1 && packet.scan.signals.count == 2)
        precondition(packet.scan.signals[0].token == UInt64.max && packet.scan.signals[1].channel == 11)
        let fix = Fix(51.51111, -0.15555, 2)!
        let nearby = packet.located(at: fix, measured: now, received: now)
        precondition(nearby.location?.accuracy == 100 && nearby.location?.latitude == 51.511)
        precondition(packet.located(at: fix, measured: now, received: now.addingTimeInterval(90)).location == nil)
        precondition(packet.located(at: fix, measured: now.addingTimeInterval(-100), received: now).location == nil)
        bytes[91] ^= 1
        precondition((try? BoardPacket(bytes, now: now)) == nil)
        precondition((try? BoardPacket(bytes.prefix(120), now: now)) == nil)
        var archive = Archive()
        archive.merge([nearby, packet.scan], now: now)
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        let file = folder.appending(path: "test.json")
        defer { try? FileManager.default.removeItem(at: folder) }
        try archive.write(to: file)
        try Archive.verifySaved(packet.scan, at: file)
        var wrong = packet.scan
        wrong.signals.removeAll()
        do {
            try Archive.verifySaved(wrong, at: file)
            preconditionFailure("Mismatched scan acknowledged")
        } catch CocoaError.fileWriteUnknown {}
        archive = try Archive.load(from: file)
        precondition(archive.scans.count == 1 && archive.scans[nearby.id]?.location == fix)
        archive.merge([nearby], now: now, clearedAt: now)
        precondition(archive.scans.isEmpty)
        archive.merge([nearby], now: now.addingTimeInterval(100))
        precondition(archive.scans.isEmpty)
        archive = Archive()
        archive.merge([nearby], now: nearby.date.addingTimeInterval(Scan.lifetime))
        precondition(archive.scans.isEmpty)
        let devices = Device.group(Scan.demo(now: now))
        precondition(devices.count == 2 && devices[0].visits.count == 4)
        print("Cross-platform packet, retention, offline location and replay checks passed")
    }
}
