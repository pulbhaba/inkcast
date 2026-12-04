package tech.akbo.inkcast

/** What a look at the page does with it. */
enum class GateResult {
    /** A hand is over the page, so the drawing may be half done or hidden. */
    HAND_OVER_PAGE,

    /** The page has changed within `settleMillis`: the pen is still moving, or this is the first look. */
    PAGE_CHANGING,

    /** The page matches the last page sent: no new ink. */
    UNCHANGED,

    /** New ink has settled, but the last page went less than `minGapMillis` ago. */
    TOO_SOON,

    /** The page has settled, is uncovered and has new ink: send it, then call `sent`. */
    SEND,
}

/**
 * Watches the page look by look and lets it through once new ink has settled: the page has looked the same for
 * `settleMillis` (the pen has lifted), it differs from the last page sent, and no hand is over it. Thumbs are compared
 * pixel by pixel; a pixel counts as changed when its grey level moves by more than `pixelThreshold`. If new ink waits
 * `maxWaitMillis` without the page settling, and no hand is over it, it goes anyway: the server ignores small jitter,
 * so a page that flickers must not hold drawing back. Not thread-safe: one thread looks.
 */
class StabilityGate(
    private val pixelThreshold: Int = 24,
    /** Changed pixels from the previous look at or above which the page is still changing. */
    private val stillPixels: Int = 4,
    /** Changed pixels from the last page sent at or above which there is new ink. */
    private val newInkPixels: Int = 4,
    /** How long the page must look the same before new ink goes, so a pause between strokes doesn't cut a shape. */
    private val settleMillis: Long = 700,
    /** How long new ink may wait for the page to settle. */
    private val maxWaitMillis: Long = 4000,
) {
    /** The shortest time between two pages sent. */
    @Volatile var minGapMillis: Long = 1000

    private var previous: Thumb? = null
    private var changedAt = 0L
    @Volatile private var lastSent: Thumb? = null
    @Volatile private var lastSentAt: Long? = null
    private var newInkSince: Long? = null

    /**
     * Looks at the page at `now`, in milliseconds. `handOverPage` is asked only when the page would go, since finding
     * a hand is the slow part of a look.
     */
    fun look(now: Long, current: Thumb, handOverPage: () -> Boolean): GateResult {
        val first = previous == null
        if (previous?.let { current.changedPixels(it, pixelThreshold) < stillPixels } != true) {
            changedAt = now
        }
        previous = current
        val lastSent = lastSent
        if (lastSent != null && current.changedPixels(lastSent, pixelThreshold) < newInkPixels) {
            newInkSince = null
            return GateResult.UNCHANGED
        }
        val since = newInkSince ?: now
        newInkSince = since
        val settled = !first && now - changedAt >= settleMillis
        if (!settled && now - since < maxWaitMillis) {
            return GateResult.PAGE_CHANGING
        }
        val lastSentAt = lastSentAt
        if (lastSentAt != null && now - lastSentAt < minGapMillis) {
            return GateResult.TOO_SOON
        }
        return if (handOverPage()) GateResult.HAND_OVER_PAGE else GateResult.SEND
    }

    /** The page `thumb` went at `now`; later looks compare against it. */
    fun sent(thumb: Thumb, now: Long) {
        lastSent = thumb
        lastSentAt = now
        newInkSince = null
    }

    /** Forgets the last page sent, so the page goes again: the server may have an empty board. Any thread. */
    fun forgetSent() {
        lastSent = null
        lastSentAt = null
    }

    /** Starts watching afresh, as after a pause. */
    fun restart() {
        previous = null
        newInkSince = null
    }
}
