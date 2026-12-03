/// The messages the phone sends on the server's `/phone` WebSocket, as protocol/README.md describes them.
public enum PhoneMessage {
    /// Until pairing arrives the server takes any token, and the apps send this one.
    public static let lanPairingToken = "lan"

    /// The largest binary message the server takes.
    public static let maxFrameBytes = 1 << 20

    /// The text message that opens every connection.
    public static func hello(pairingToken: String) -> String {
        "{\"type\":\"hello\",\"pairingToken\":\(jsonString(pairingToken))}"
    }

    /// The text message sent every 5 s; the server drops a phone it hasn't heard from in 15 s.
    public static func heartbeat(sentAt: Int64) -> String {
        "{\"type\":\"heartbeat\",\"sentAt\":\(sentAt)}"
    }

    /// The binary message carrying one page: the header's length as 4 big-endian bytes, the `frame` JSON header,
    /// then the JPEG. `capturedAt` is in milliseconds since the epoch.
    public static func frame(seq: Int, capturedAt: Int64, jpeg: [UInt8]) -> [UInt8] {
        let header = Array("{\"type\":\"frame\",\"seq\":\(seq),\"capturedAt\":\(capturedAt)}".utf8)
        let length = UInt32(header.count)
        var message = [UInt8(length >> 24 & 0xff), UInt8(length >> 16 & 0xff), UInt8(length >> 8 & 0xff), UInt8(length & 0xff)]
        message.reserveCapacity(4 + header.count + jpeg.count)
        message += header
        message += jpeg
        return message
    }

    /// `text` as a JSON string literal, quotes included.
    private static func jsonString(_ text: String) -> String {
        var escaped = "\""
        for scalar in text.unicodeScalars {
            switch scalar {
            case "\"": escaped += "\\\""
            case "\\": escaped += "\\\\"
            case "\n": escaped += "\\n"
            case "\r": escaped += "\\r"
            case "\t": escaped += "\\t"
            case _ where scalar.value < 0x20:
                let hex = String(scalar.value, radix: 16)
                escaped += "\\u" + String(repeating: "0", count: 4 - hex.count) + hex
            default: escaped.unicodeScalars.append(scalar)
            }
        }
        return escaped + "\""
    }
}
