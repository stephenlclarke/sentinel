import Foundation

struct BoardPacket {
    static let length = 3868
    let nonce: UInt64
    let scan: Scan

    enum Issue: Error { case damaged, clock }

    init(_ bytes: Data, now: Date) throws {
        guard bytes.count == Self.length else { throw Issue.damaged }
        func number<T: FixedWidthInteger>(_ offset: Int) -> T {
            T(littleEndian: bytes.withUnsafeBytes { $0.loadUnaligned(fromByteOffset: offset, as: T.self) })
        }
        let format: UInt32 = number(0)
        let stamp: UInt32 = number(4)
        let id: UInt64 = number(8)
        let ble: UInt16 = number(16), wifi: UInt16 = number(18)
        let partial: UInt32 = number(20)
        var crc = UInt32.max
        for byte in bytes.dropLast(4) {
            crc ^= UInt32(byte)
            for _ in 0..<8 { crc = crc & 1 == 1 ? (crc >> 1) ^ 0xedb88320 : crc >> 1 }
        }
        guard format == 0x31544e53, id != 0, ble <= 192, wifi <= 192,
              ~crc == number(Self.length - 4) else { throw Issue.damaged }
        let date = Date(timeIntervalSince1970: TimeInterval(stamp))
        guard stamp >= 1767225600, date <= now.addingTimeInterval(5) else { throw Issue.clock }
        let signals = (0..<Int(ble + wifi)).map { index -> Signal in
            let pos = 24 + 10 * index
            let channel: UInt8 = number(pos + 9)
            let strength: Int8 = number(pos + 8)
            let fields = [channel == 0 ? "" : "Channel \(channel)", partial == 0 ? "" : "Partial scan"]
            return Signal(token: number(pos), ble: index < Int(ble), strength: Int(strength), channel: Int(channel),
                          details: fields.filter { !$0.isEmpty }.joined(separator: " / "))
        }
        nonce = id
        // The board records UTC, not a guessed time zone from the importing device.
        scan = Scan(id: "board-" + String(id, radix: 16), source: "LilyGO", date: date,
                    offset: 0, location: nil, signals: signals)
    }

    func located(at fix: Fix?, measured: Date, received: Date) -> Scan {
        var copy = scan
        if abs(scan.date.timeIntervalSince(measured)) <= 30 && abs(scan.date.timeIntervalSince(received)) <= 30 {
            copy.location = fix
        }
        return copy
    }
}
