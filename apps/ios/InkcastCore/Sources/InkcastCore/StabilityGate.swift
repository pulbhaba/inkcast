/// What a look at the page does with it.
public enum GateResult: Equatable, Sendable {
    /// A hand is over the page, so the drawing may be half done or hidden.
    case handOverPage
    /// The page has changed within `settleSeconds`: the pen is still moving, or this is the first look.
    case pageChanging
    /// The page matches the last page sent: no new ink.
    case unchanged
    /// New ink has settled, but the last page went less than `minGapSeconds` ago.
    case tooSoon
    /// The page has settled, is uncovered and has new ink: send it, then call `sent`.
    case send
}

/// Watches the page look by look and lets it through once new ink has settled: the page has looked the same for
/// `settleSeconds` (the pen has lifted), it differs from the last page sent, and no hand is over it. Thumbs are
/// compared pixel by pixel; a pixel counts as changed when its grey level moves by more than `pixelThreshold`. If
/// new ink waits `maxWaitSeconds` without the page settling, and no hand is over it, it goes anyway: the server
/// ignores small jitter, so a page that flickers must not hold drawing back.
public struct StabilityGate: Sendable {
    public var pixelThreshold = 24
    /// Changed pixels from the previous look at or above which the page is still changing.
    public var stillPixels = 4
    /// Changed pixels from the last page sent at or above which there is new ink.
    public var newInkPixels = 4
    /// How long the page must look the same before new ink goes, so a pause between strokes doesn't cut a shape.
    public var settleSeconds = 0.7
    /// How long new ink may wait for the page to settle.
    public var maxWaitSeconds = 4.0
    /// The shortest time between two pages sent.
    public var minGapSeconds = 1.0

    private var previous: Thumb?
    private var changedAt = 0.0
    private var lastSent: Thumb?
    private var lastSentAt: Double?
    private var newInkSince: Double?

    public init() {}

    /// Looks at the page at time `now`, in seconds. `handOverPage` is asked only when the page would go, since
    /// finding a hand is the slow part of a look.
    public mutating func look(now: Double, current: Thumb, handOverPage: () -> Bool) -> GateResult {
        if previous.map({ current.changedPixels(from: $0, threshold: pixelThreshold) >= stillPixels }) ?? true {
            changedAt = now
        }
        let first = previous == nil
        previous = current
        if let lastSent, current.changedPixels(from: lastSent, threshold: pixelThreshold) < newInkPixels {
            newInkSince = nil
            return .unchanged
        }
        let since = newInkSince ?? now
        newInkSince = since
        let settled = !first && now - changedAt >= settleSeconds
        guard settled || now - since >= maxWaitSeconds else {
            return .pageChanging
        }
        if let lastSentAt, now - lastSentAt < minGapSeconds {
            return .tooSoon
        }
        return handOverPage() ? .handOverPage : .send
    }

    /// The page `thumb` went at `now`; later looks compare against it.
    public mutating func sent(_ thumb: Thumb, now: Double) {
        lastSent = thumb
        lastSentAt = now
        newInkSince = nil
    }

    /// Forgets the last page sent, so the page goes again: the server may have an empty board.
    public mutating func forgetSent() {
        lastSent = nil
        lastSentAt = nil
    }

    /// Starts watching afresh, as after a pause.
    public mutating func restart() {
        previous = nil
        newInkSince = nil
    }
}
