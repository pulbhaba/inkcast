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

    fun thumb(page: Bitmap): Thumb {
        val scale = THUMB_LONG_SIDE.toFloat() / max(page.width, page.height)
        val width = max(1, (page.width * scale).roundToInt())
        val height = max(1, (page.height * scale).roundToInt())
        val small = Bitmap.createScaledBitmap(page, width, height, true)
        val argb = IntArray(width * height)
        small.getPixels(argb, 0, width, 0, 0, width, height)
        return Thumb.fromArgb(width, height, argb)
    }
}
