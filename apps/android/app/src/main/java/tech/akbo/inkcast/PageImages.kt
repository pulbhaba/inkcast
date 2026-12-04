package tech.akbo.inkcast

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Matrix
import android.graphics.Paint
import java.io.ByteArrayOutputStream
import kotlin.math.max
import kotlin.math.roundToInt

/** Bitmap steps of each tick: turning the camera frame upright, flattening the page and shrinking it to a thumb. */
object PageImages {
    /** The long side of a saved page, as the server expects it. */
    const val PAGE_LONG_SIDE = 1600

    private const val THUMB_LONG_SIDE = 160

    /** Keeps a 1600 px page of handwriting well under the server's 1 MiB message limit. */
    private const val JPEG_QUALITY = 70

    fun upright(frame: Bitmap, rotationDegrees: Int): Bitmap {
        if (rotationDegrees == 0) {
            return frame
        }
        val matrix = Matrix().apply { postRotate(rotationDegrees.toFloat()) }
        return Bitmap.createBitmap(frame, 0, 0, frame.width, frame.height, matrix, true)
    }

    /** The page inside `quad`, warped to a rectangle; null when the corners don't outline a page. */
    fun flatten(image: Bitmap, quad: PageQuad): Bitmap? {
        val size = quad.flattenedSize(image.width, image.height, PAGE_LONG_SIDE)
        val source = quad.corners.flatMap { listOf(it.x * image.width, it.y * image.height) }.toFloatArray()
        val width = size.width.toFloat()
        val height = size.height.toFloat()
        val target = floatArrayOf(0f, 0f, width, 0f, width, height, 0f, height)
        val matrix = Matrix()
        if (!matrix.setPolyToPoly(source, 0, target, 0, 4)) {
            return null
        }
        val page = Bitmap.createBitmap(size.width, size.height, Bitmap.Config.ARGB_8888)
        Canvas(page).drawBitmap(image, matrix, Paint(Paint.FILTER_BITMAP_FLAG))
        return page
    }

    /** The page as a JPEG, encoded once for both the server and Pictures/Inkcast. */
    fun jpeg(page: Bitmap): ByteArray {
        val bytes = ByteArrayOutputStream()
        page.compress(Bitmap.CompressFormat.JPEG, JPEG_QUALITY, bytes)
        return bytes.toByteArray()
    }

    /**
     * The page shrunk to `THUMB_LONG_SIDE` by halving it until the last step is less than half: a filtered scale
     * samples only the four pixels around each point, so one big step would skip most of a thin pen line and let tiny
     * camera jitter flip whole thumb pixels, while each halving averages every pixel.
     */
    fun thumb(page: Bitmap): Thumb {
        var small = page
        while (max(small.width, small.height) >= THUMB_LONG_SIDE * 2) {
            small = shrink(small, max(1, small.width / 2), max(1, small.height / 2), page)
        }
        val scale = THUMB_LONG_SIDE.toFloat() / max(page.width, page.height)
        val width = max(1, (page.width * scale).roundToInt())
        val height = max(1, (page.height * scale).roundToInt())
        small = shrink(small, width, height, page)
        val argb = IntArray(width * height)
        small.getPixels(argb, 0, width, 0, 0, width, height)
        if (small !== page) {
            small.recycle()
        }
        return Thumb.fromArgb(width, height, argb)
    }

    /** `bitmap` scaled to `width` by `height`, recycling it unless it is `keep`. */
    private fun shrink(bitmap: Bitmap, width: Int, height: Int, keep: Bitmap): Bitmap {
        if (bitmap.width == width && bitmap.height == height) {
            return bitmap
        }
        val scaled = Bitmap.createScaledBitmap(bitmap, width, height, true)
        if (bitmap !== keep && scaled !== bitmap) {
            bitmap.recycle()
        }
        return scaled
    }
}
