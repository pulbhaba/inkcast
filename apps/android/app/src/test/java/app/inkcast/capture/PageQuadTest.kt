package app.inkcast.capture

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class PageQuadTest {
    private val square = PageQuad(Corner(0.25f, 0.25f), Corner(0.75f, 0.25f), Corner(0.75f, 0.75f), Corner(0.25f, 0.75f))

    @Test
    fun `moved corner stays inside the image`() {
        assertEquals(Corner(1f, 0f), square.moved(1, Corner(1.4f, -0.2f)).topRight)
    }

    @Test
    fun `flattened size keeps the page aspect`() {
        // Half of a 2000x3000 image is 1000x1500, scaled down to a 1000 px long side.
        assertEquals(PixelSize(667, 1000), square.flattenedSize(2000, 3000, longSide = 1000))
    }

    @Test
    fun `flattened size never scales up`() {
        assertEquals(PixelSize(500, 750), square.flattenedSize(1000, 1500, longSide = 1600))
    }

    @Test
    fun `contains points inside a skewed quad only`() {
        val skewed = PageQuad(Corner(0.3f, 0.1f), Corner(0.9f, 0.2f), Corner(0.8f, 0.9f), Corner(0.1f, 0.8f))
        assertTrue(Corner(0.5f, 0.5f) in skewed)
        assertFalse(Corner(0.15f, 0.15f) in skewed)
        assertFalse(Corner(0.95f, 0.5f) in skewed)
    }
}
