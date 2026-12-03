/// What a tick does with its page.
public enum GateResult: Equatable, Sendable {
    /// A hand is over the page, so the drawing may be half done or hidden.
    case handOverPage
    /// The page differs from the previous tick: the pen is still moving, or this is the first tick.
    case pageChanging
    /// The page is still but matches the last page sent: no new ink.
    case unchanged
    /// The page is still, uncovered and has new ink.
    case send
}

/// Sends a page only when no hand is over it, it matches the previous tick (so the pen has lifted) and it differs
/// from the last page sent. Thumbs are compared pixel by pixel; a pixel counts as changed when its grey level moves
/// by more than `pixelThreshold`.
public struct StabilityGate: Sendable {
    public var pixelThreshold = 24
    /// Changed pixels from the previous tick at or above which the page is still changing.
    public var stillPixels = 4
    /// Changed pixels from the last page sent at or above which there is new ink.
    public var newInkPixels = 4

    public init() {}

    public func decide(previous: Thumb?, current: Thumb, lastSent: Thumb?, handOverPage: Bool) -> GateResult {
        if handOverPage {
            return .handOverPage
        }
        guard let previous, current.changedPixels(from: previous, threshold: pixelThreshold) < stillPixels else {
            return .pageChanging
        }
        if let lastSent, current.changedPixels(from: lastSent, threshold: pixelThreshold) < newInkPixels {
            return .unchanged
        }
        return .send
    }
}
