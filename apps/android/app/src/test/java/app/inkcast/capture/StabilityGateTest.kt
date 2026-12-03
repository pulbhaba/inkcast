package app.inkcast.capture

import org.junit.Assert.assertEquals
import org.junit.Test

class StabilityGateTest {
    private val gate = StabilityGate()

    /** A white 20x20 thumb with `inked` pixels drawn black from the top left. */
    private fun page(inked: Int = 0) = Thumb(20, 20, ByteArray(400) { if (it < inked) 0 else 255.toByte() })

    @Test
    fun `first tick waits for a second look`() {
        assertEquals(GateResult.PAGE_CHANGING, gate.decide(previous = null, page(), lastSent = null, handOverPage = false))
    }

    @Test
    fun `first still page is sent`() {
        assertEquals(GateResult.SEND, gate.decide(page(), page(), lastSent = null, handOverPage = false))
    }

    @Test
    fun `hand over the page holds the tick back`() {
        assertEquals(GateResult.HAND_OVER_PAGE, gate.decide(page(10), page(10), page(), handOverPage = true))
    }

    @Test
    fun `page still being drawn on is not sent`() {
        assertEquals(GateResult.PAGE_CHANGING, gate.decide(page(10), page(30), page(), handOverPage = false))
    }

    @Test
    fun `still page with new ink is sent`() {
        assertEquals(GateResult.SEND, gate.decide(page(30), page(30), page(), handOverPage = false))
    }

    @Test
    fun `still page matching the last one sent is not sent again`() {
        assertEquals(GateResult.UNCHANGED, gate.decide(page(30), page(30), page(30), handOverPage = false))
    }

    @Test
    fun `noise below the pixel threshold is ignored`() {
        val noisy = Thumb(20, 20, ByteArray(400) { 240.toByte() })
        assertEquals(GateResult.UNCHANGED, gate.decide(page(), noisy, page(), handOverPage = false))
    }
}
