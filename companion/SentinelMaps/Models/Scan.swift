import Foundation

struct Fix: Codable, Hashable {
    let latitude: Double
    let longitude: Double
    let accuracy: Int

    init?(_ lat: Double, _ lon: Double, _ metres: Double) {
        guard (-90...90).contains(lat), (-180...180).contains(lon),
              (0...100_000).contains(metres) else { return nil }
        latitude = (lat * 1000).rounded() / 1000
        longitude = (lon * 1000).rounded() / 1000
        accuracy = max(100, Int(metres.rounded(.up)))
    }
}

struct Signal: Codable, Hashable {
    let token: UInt64
    let ble: Bool
    var name = ""
    var strength = 0
    var channel = 0
    var details = ""

    var radio: String { ble ? "Bluetooth LE" : "Wi-Fi" }
    var code: String { String(format: "#%06X", token & 0xffffff) }
    var title: String { name.isEmpty ? "\(radio) \(code)" : name }
    var key: String { "\(ble ? "b" : "w")-\(String(token, radix: 16))" }
}

struct Scan: Codable, Identifiable, Equatable {
    static let lifetime: TimeInterval = 7 * 86400
    let id: String
    let source: String
    let date: Date
    let offset: Int
    var location: Fix?
    var signals: [Signal]

    func valid(at now: Date, after clear: Date) -> Bool {
        date > max(now.addingTimeInterval(-Self.lifetime), clear) && date <= now.addingTimeInterval(5)
    }

    static func demo(now: Date) -> [Scan] {
        let ble = Signal(token: 0x79bd87, ble: true, name: "Trail sensor", strength: -71)
        let wifi = Signal(token: 0x123456, ble: false, name: "Station Wi-Fi", strength: -64, channel: 11)
        let points = [Fix(51.503, -0.119, 110), Fix(51.509, -0.121, 120), nil,
                      Fix(51.509, -0.121, 120)]
        return points.enumerated().map { index, point in
            Scan(id: "demo-\(index)", source: "Demo", date: now.addingTimeInterval(-Double(index * 3700)),
                 offset: 0, location: point, signals: index == 1 ? [ble, wifi] : [ble])
        }
    }
}

struct Visit: Identifiable {
    let scan: Scan
    let signal: Signal
    var id: String { scan.id }
    var stamp: String {
        var style = Date.FormatStyle().weekday(.abbreviated).day().month().hour().minute().second()
        style.timeZone = TimeZone(secondsFromGMT: scan.offset) ?? .gmt
        return scan.date.formatted(style) + " " + (style.timeZone.abbreviation(for: scan.date) ?? "")
    }
}

struct Device: Identifiable {
    let id: String
    let visits: [Visit]
    var latest: Visit { visits[0] }

    static func group(_ scans: [Scan]) -> [Device] {
        var groups: [String: [Visit]] = [:]
        for scan in scans.sorted(by: { $0.date > $1.date }) {
            for signal in scan.signals {
                groups["\(scan.source)-\(signal.key)", default: []].append(Visit(scan: scan, signal: signal))
            }
        }
        return groups.map { Device(id: $0.key, visits: $0.value) }.sorted {
            if $0.visits.count != $1.visits.count { return $0.visits.count > $1.visits.count }
            if $0.latest.scan.date != $1.latest.scan.date { return $0.latest.scan.date > $1.latest.scan.date }
            return $0.id < $1.id
        }
    }
}
