/// How long to wait before reconnecting: 1 s after the first failure, doubling up to 30 s, so a server that comes
/// back is found quickly without hammering one that is gone.
public struct Backoff: Sendable {
    public var first = 1.0
    public var longest = 30.0

    public init() {}

    /// The wait in seconds after `failures` failed attempts in a row, counting from 1.
    public func delay(afterFailures failures: Int) -> Double {
        min(longest, first * Double(1 << min(max(failures - 1, 0), 30)))
    }
}
