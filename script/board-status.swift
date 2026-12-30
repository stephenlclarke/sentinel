import Foundation

@main
struct BoardStatus {
    static func main() {
        do {
            let usb = try USB(path: CommandLine.arguments.dropFirst().first)
            print(try usb.status())
            if CommandLine.arguments.contains("--set-clock") {
                try usb.setClock()
                print(try usb.status())
            }
            if CommandLine.arguments.contains("--peek") {
                guard try usb.command("GET") == "DATA \(BoardPacket.length)" else { throw USB.Issue.unexpectedReply }
                let packet = try BoardPacket(usb.read(BoardPacket.length), now: Date())
                let ble = packet.scan.signals.filter(\.ble).count
                print("Verified oldest stop: \(ble) BLE and \(packet.scan.signals.count - ble) Wi-Fi. Still queued.")
            }
        } catch {
            print("Board status failed: \(error)")
            exit(1)
        }
    }
}
