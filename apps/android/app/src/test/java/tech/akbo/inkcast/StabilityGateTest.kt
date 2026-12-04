package tech.akbo.inkcast

import org.junit.Assert.assertEquals
import org.junit.Test

class StabilityGateTest {
    /** A white 20x20 thumb with `inked` pixels drawn black from the top left. */
    private fun page(inked: Int = 0) = Thumb(20, 20, ByteArray(400) { if (it < inked) 0 else 255.toByte() })

    private fun StabilityGate.at(now: Long, thumb: Thumb, hand: Boolean = false) = look(now, thumb) { hand }

    @Test
    fun `first look waits for the page to settle`() {
        val gate = StabilityGate()
        assertEquals(GateResult.PAGE_CHANGING, gate.at(0, page()))
        assertEquals(GateResult.PAGE_CHANGING, gate.at(250, page()))
        assertEquals(GateResult.SEND, gate.at(750, page()))
    }

    @Test
    fun `new ink goes once the pen has lifted for the settle time`() {
        val gate = StabilityGate().apply { sent(page(), 0) }
        assertEquals(GateResult.PAGE_CHANGING, gate.at(1000, page(10)))
        assertEquals(GateResult.PAGE_CHANGING, gate.at(1250, page(30)))
        assertEquals(GateResult.PAGE_CHANGING, gate.at(1500, page(30)))
        assertEquals(GateResult.SEND, gate.at(1950, page(30)))
    }

    @Test
    fun `a pause shorter than the settle time does not cut the drawing`() {
        val gate = StabilityGate().apply { sent(page(), 0) }
        assertEquals(GateResult.PAGE_CHANGING, gate.at(1000, page(10)))
        assertEquals(GateResult.PAGE_CHANGING, gate.at(1500, page(10)))
        assertEquals(GateResult.PAGE_CHANGING, gate.at(1600, page(40)))
        assertEquals(GateResult.PAGE_CHANGING, gate.at(2000, page(40)))
    }

    @Test
    fun `a page matching the last one sent is not sent again`() {
        val gate = StabilityGate().apply { sent(page(30), 0) }
        for (now in 1000L until 10_000L step 250) {
            assertEquals(GateResult.UNCHANGED, gate.at(now, page(30)))
        }
    }

    @Test
    fun `a hand over the page holds it back until it goes`() {
        val gate = StabilityGate().apply { sent(page(), 0) }
        gate.at(1000, page(30))
        assertEquals(GateResult.HAND_OVER_PAGE, gate.at(2000, page(30), hand = true))
        assertEquals(GateResult.SEND, gate.at(2250, page(30)))
    }

    @Test
    fun `the hand is looked for only when the page would go`() {
        val gate = StabilityGate().apply { sent(page(), 0) }
        var asked = 0
        gate.look(1000, page(30)) { asked++; false }
        assertEquals(0, asked)
        gate.look(2000, page(30)) { asked++; false }
        assertEquals(1, asked)
    }

    @Test
    fun `new ink on a page that never settles goes after the longest wait`() {
        val gate = StabilityGate().apply { sent(page(), 0) }
        val results = (0..16).map { step -> gate.at(1000L + step * 250, page(if (step % 2 == 0) 30 else 40)) }
        assertEquals(List(16) { GateResult.PAGE_CHANGING }, results.dropLast(1))
        assertEquals(GateResult.SEND, results.last())
    }

    @Test
    fun `pages go no closer than the shortest gap`() {
        val gate = StabilityGate().apply {
            minGapMillis = 3000
            sent(page(), 0)
        }
        gate.at(250, page(30))
        assertEquals(GateResult.TOO_SOON, gate.at(1000, page(30)))
        assertEquals(GateResult.SEND, gate.at(3000, page(30)))
    }

    @Test
    fun `forgetting the last page sends the same page again`() {
        val gate = StabilityGate().apply { sent(page(30), 0) }
        assertEquals(GateResult.UNCHANGED, gate.at(1000, page(30)))
        gate.forgetSent()
        assertEquals(GateResult.SEND, gate.at(2000, page(30)))
    }

    @Test
    fun `noise below the pixel threshold is ignored`() {
        val gate = StabilityGate().apply { sent(page(), 0) }
        val noisy = Thumb(20, 20, ByteArray(400) { 240.toByte() })
        assertEquals(GateResult.UNCHANGED, gate.at(1000, noisy))
    }
}
