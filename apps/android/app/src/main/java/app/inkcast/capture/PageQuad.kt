package app.inkcast.capture

import kotlin.math.hypot
import kotlin.math.max
import kotlin.math.roundToInt

/** A point in the upright camera image, as fractions of its width and height. */
data class Corner(val x: Float, val y: Float)

data class PixelSize(val width: Int, val height: Int)

/** The page's four corners, clockwise from the top left, as fractions of the upright camera image. */
data class PageQuad(val topLeft: Corner, val topRight: Corner, val bottomRight: Corner, val bottomLeft: Corner) {
    val corners: List<Corner> get() = listOf(topLeft, topRight, bottomRight, bottomLeft)

    /** This quad with corner `index` (0 is the top left, then clockwise) moved to `to`, kept inside the image. */
    fun moved(index: Int, to: Corner): PageQuad {
        val corner = Corner(to.x.coerceIn(0f, 1f), to.y.coerceIn(0f, 1f))
        return when (index) {
            0 -> copy(topLeft = corner)
            1 -> copy(topRight = corner)
            2 -> copy(bottomRight = corner)
            3 -> copy(bottomLeft = corner)
            else -> throw IndexOutOfBoundsException("a quad has corners 0 to 3, not $index")
        }
    }

    /**
     * The flattened page's size for an image of `imageWidth` by `imageHeight`: its aspect from the mean lengths of
     * opposite edges, scaled so the long side is at most `longSide`. Never larger than the page's own pixels.
     */
    fun flattenedSize(imageWidth: Int, imageHeight: Int, longSide: Int): PixelSize {
        fun length(a: Corner, b: Corner) = hypot((a.x - b.x) * imageWidth, (a.y - b.y) * imageHeight)
        val width = (length(topLeft, topRight) + length(bottomLeft, bottomRight)) / 2
        val height = (length(topLeft, bottomLeft) + length(topRight, bottomRight)) / 2
        val scale = minOf(1f, longSide / max(max(width, height), 1f))
        return PixelSize(max(1, (width * scale).roundToInt()), max(1, (height * scale).roundToInt()))
    }

    /** Whether `point` is inside the quad, by counting edge crossings of a ray to the right. */
    operator fun contains(point: Corner): Boolean {
        var inside = false
        val points = corners
        for (i in points.indices) {
            val a = points[i]
            val b = points[(i + 1) % points.size]
            if ((a.y > point.y) != (b.y > point.y) && point.x < a.x + (point.y - a.y) / (b.y - a.y) * (b.x - a.x)) {
                inside = !inside
            }
        }
        return inside
    }

    companion object {
        /** A page outline in the middle of the frame, to drag onto the real page. */
        val DEFAULT = PageQuad(Corner(0.15f, 0.1f), Corner(0.85f, 0.1f), Corner(0.85f, 0.9f), Corner(0.15f, 0.9f))
    }
}
