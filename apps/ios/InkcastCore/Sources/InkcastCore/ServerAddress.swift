/// Where the server's `/phone` WebSocket is. People type `192.168.0.97:8686`, a bare host, or a whole
/// `ws://192.168.0.97:8686/phone`; each becomes a `ws://host:port/phone` URL, with the server's default port when
/// none is given. Only plain `ws://` for now: TLS arrives with pairing.
public struct ServerAddress: Equatable, Sendable {
    public static let defaultPort = 8686

    public let host: String
    public let port: Int
    public let path: String

    /// Nil when `text` isn't an address, such as an empty field, another scheme or a port out of range.
    public init?(_ text: String) {
        var rest = text.drop(while: \.isWhitespace)
        while rest.last?.isWhitespace == true {
            rest = rest.dropLast()
        }
        if rest.lowercased().hasPrefix("ws://") {
            rest = rest.dropFirst(5)
        } else if rest.contains("://") {
            return nil
        }
        let slash = rest.firstIndex(of: "/") ?? rest.endIndex
        let authority = rest[..<slash]
        let path = rest[slash...]
        // A bracketed IPv6 host keeps its colons; otherwise the last colon starts the port.
        var portSearchStart = authority.startIndex
        if authority.hasPrefix("[") {
            guard let bracket = authority.firstIndex(of: "]") else {
                return nil
            }
            portSearchStart = authority.index(after: bracket)
        }
        var host = authority
        var port = Self.defaultPort
        if let colon = authority[portSearchStart...].lastIndex(of: ":") {
            host = authority[..<colon]
            guard let number = Int(authority[authority.index(after: colon)...]), (1...65535).contains(number) else {
                return nil
            }
            port = number
        }
        guard !host.isEmpty, !host.contains(where: { $0.isWhitespace || "@?#".contains($0) }) else {
            return nil
        }
        self.host = String(host)
        self.port = port
        self.path = path.isEmpty || path == "/" ? "/phone" : String(path)
    }

    /// The URL to open, such as `ws://192.168.0.97:8686/phone`.
    public var url: String {
        "ws://\(host):\(port)\(path)"
    }

    /// The address as the app shows it, such as `192.168.0.97:8686`.
    public var display: String {
        "\(host):\(port)"
    }
}
