#if os(macOS)
import Darwin
import Foundation

final class USB {
    enum Issue: Error { case unavailable, timeout, unexpectedReply, invalidClock }
    private let fd: Int32

    init(path: String? = nil) throws {
        let ports = try FileManager.default.contentsOfDirectory(atPath: "/dev").filter { $0.hasPrefix("cu.usbmodem") }
        guard let port = path ?? (ports.count == 1 ? "/dev/" + ports[0] : nil),
              port.hasPrefix("/dev/cu.usbmodem"), !port.dropFirst(5).contains("/") else { throw Issue.unavailable }
        fd = Darwin.open(port, O_RDWR | O_NOCTTY | O_NONBLOCK)
        guard fd >= 0 else { throw Issue.unavailable }
        var tty = termios()
        guard tcgetattr(fd, &tty) == 0 else { Darwin.close(fd); throw Issue.unavailable }
        cfmakeraw(&tty)
        tty.c_cflag |= UInt(CLOCAL | CREAD)
        cfsetspeed(&tty, speed_t(B115200))
        guard tcsetattr(fd, TCSANOW, &tty) == 0 else { Darwin.close(fd); throw Issue.unavailable }
        tcflush(fd, TCIFLUSH)
    }

    deinit { Darwin.close(fd) }

    func read(_ count: Int, until deadline: DispatchTime = .now() + .seconds(6)) throws -> Data {
        var result = Data()
        while result.count < count && DispatchTime.now() < deadline {
            var descriptor = pollfd(fd: fd, events: Int16(POLLIN), revents: 0)
            if poll(&descriptor, 1, 200) <= 0 { continue }
            var buffer = [UInt8](repeating: 0, count: count - result.count)
            let n = Darwin.read(fd, &buffer, buffer.count)
            guard n > 0 else { throw Issue.unavailable }
            result.append(contentsOf: buffer.prefix(n))
        }
        guard result.count == count else { throw Issue.timeout }
        return result
    }

    private func send(_ request: String) throws {
        let data = Array((request + "\n").utf8)
        guard Darwin.write(fd, data, data.count) == data.count else { throw Issue.unavailable }
    }

    private func readLine(until deadline: DispatchTime) throws -> String {
        var line = Data()
        while line.count < 300 {
            let byte = try read(1, until: deadline)[0]
            if byte == 10 { return String(decoding: line, as: UTF8.self) }
            if byte != 13 { line.append(byte) }
        }
        throw Issue.unexpectedReply
    }

    func command(_ request: String) throws -> String {
        try send(request)
        return try readLine(until: .now() + .seconds(6))
    }

    func status() throws -> String {
        // The USB port can appear several seconds before the firmware accepts commands.
        for _ in 0..<3 {
            try send("STATUS")
            let deadline = DispatchTime.now() + .seconds(3)
            do {
                while true {
                    let line = try readLine(until: deadline)
                    if line.hasPrefix("SENTINEL 1 ") { return line }
                }
            } catch Issue.timeout { continue }
        }
        throw Issue.timeout
    }

    func setClock() throws {
        let utc = Int(Date().timeIntervalSince1970)
        let answer = try command("TIME \(utc)")
        guard answer == "TIME \(utc)" || answer == "TIME \(utc + 1)" else { throw Issue.invalidClock }
    }

    func drain(save: (Scan) async throws -> Void) async throws -> Int {
        _ = try status()
        try setClock()
        var imported = 0
        while imported <= 864 {
            let header = try command("GET")
            if header == "EMPTY" { return imported }
            guard header == "DATA \(BoardPacket.length)" else { throw Issue.unexpectedReply }
            let packet = try BoardPacket(read(BoardPacket.length), now: Date())
            try await save(packet.scan)
            guard try command("ACK " + String(packet.nonce, radix: 16)) == "OK" else { throw Issue.unexpectedReply }
            imported += 1
        }
        throw Issue.unexpectedReply
    }
}
#endif
