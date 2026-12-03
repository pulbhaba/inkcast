package app.inkcast.capture

import org.junit.Assert.assertEquals
import org.junit.Test

class ThumbTest {
    @Test
    fun `greys argb with rec 601 weights`() {
        val thumb = Thumb.fromArgb(3, 1, intArrayOf(0xFFFF0000.toInt(), 0xFF00FF00.toInt(), 0xFFFFFFFF.toInt()))
        assertEquals(listOf(76, 149, 255), thumb.pixels.map { it.toInt() and 0xFF })
    }

    @Test
    fun `counts pixels that moved past the threshold`() {
        val before = Thumb(2, 2, byteArrayOf(10, 10, 10, 10))
        val after = Thumb(2, 2, byteArrayOf(10, 30, 60, 10))
        assertEquals(1, before.changedPixels(after, threshold = 24))
    }

    @Test
    fun `thumbs of different sizes differ everywhere`() {
        assertEquals(4, Thumb(2, 2, ByteArray(4)).changedPixels(Thumb(4, 1, ByteArray(4)), threshold = 24))
    }
}
