package app.inkcast.capture

/** What a tick does with its page. */
enum class GateResult {
    /** A hand is over the page, so the drawing may be half done or hidden. */
    HAND_OVER_PAGE,

    /** The page differs from the previous tick: the pen is still moving, or this is the first tick. */
    PAGE_CHANGING,

    /** The page is still but matches the last page sent: no new ink. */
    UNCHANGED,

    /** The page is still, uncovered and has new ink. */
    SEND,
}

/**
 * Sends a page only when no hand is over it, it matches the previous tick (so the pen has lifted) and it
 * differs from the last page sent. Thumbs are compared pixel by pixel; a pixel counts as changed when its grey
 * level moves by more than `pixelThreshold`.
 */
class StabilityGate(
    private val pixelThreshold: Int = 24,
    /** Changed pixels from the previous tick at or above which the page is still changing. */
    private val stillPixels: Int = 4,
    /** Changed pixels from the last page sent at or above which there is new ink. */
    private val newInkPixels: Int = 4,
) {
    fun decide(previous: Thumb?, current: Thumb, lastSent: Thumb?, handOverPage: Boolean): GateResult = when {
        handOverPage -> GateResult.HAND_OVER_PAGE
        previous == null || current.changedPixels(previous, pixelThreshold) >= stillPixels -> GateResult.PAGE_CHANGING
        lastSent != null && current.changedPixels(lastSent, pixelThreshold) < newInkPixels -> GateResult.UNCHANGED
        else -> GateResult.SEND
    }
}
