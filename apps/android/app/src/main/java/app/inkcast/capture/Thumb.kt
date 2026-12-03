package app.inkcast.capture

import kotlin.math.abs

/** A small grey copy of the flattened page, compared from tick to tick to see whether the page changed. */
class Thumb(val width: Int, val height: Int, val pixels: ByteArray) {
    init {
        require(pixels.size == width * height) { "a ${width}x$height thumb needs ${width * height} pixels, got ${pixels.size}" }
    }

    /** How many pixels differ from `other` by more than `threshold` grey levels; all of them if the sizes differ. */
    fun changedPixels(other: Thumb, threshold: Int): Int {
        if (other.width != width || other.height != height) {
            return pixels.size
        }
        var count = 0
        for (i in pixels.indices) {
            if (abs(grey(pixels[i]) - grey(other.pixels[i])) > threshold) {
                count++
            }
        }
        return count
    }

    companion object {
        /** Greys packed ARGB pixels with the Rec. 601 weights. */
        fun fromArgb(width: Int, height: Int, argb: IntArray): Thumb {
            val pixels = ByteArray(argb.size) { i ->
                val color = argb[i]
                val red = color shr 16 and 0xFF
                val green = color shr 8 and 0xFF
                val blue = color and 0xFF
                ((red * 299 + green * 587 + blue * 114) / 1000).toByte()
            }
            return Thumb(width, height, pixels)
        }

        private fun grey(value: Byte): Int = value.toInt() and 0xFF
    }
}
