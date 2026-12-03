package app.inkcast.capture

import android.content.Context
import android.graphics.Bitmap
import com.google.mediapipe.framework.image.BitmapImageBuilder
import com.google.mediapipe.tasks.core.BaseOptions
import com.google.mediapipe.tasks.vision.core.RunningMode
import com.google.mediapipe.tasks.vision.handlandmarker.HandLandmarker
import java.io.Closeable

/**
 * Finds hands with MediaPipe's hand landmarker. Only a hand over the page holds a tick back, so a hand resting
 * beside the sheet doesn't stop sending.
 */
class HandDetector(context: Context) : Closeable {
    private val landmarker = HandLandmarker.createFromOptions(
        context,
        HandLandmarker.HandLandmarkerOptions.builder()
            .setBaseOptions(BaseOptions.builder().setModelAssetPath("hand_landmarker.task").build())
            .setRunningMode(RunningMode.IMAGE)
            .setNumHands(2)
            .build(),
    )

    /** Whether any landmark of any hand in the upright `image` lies inside `quad`. */
    fun handOverPage(image: Bitmap, quad: PageQuad): Boolean {
        val result = landmarker.detect(BitmapImageBuilder(image).build())
        return result.landmarks().any { hand -> hand.any { Corner(it.x(), it.y()) in quad } }
    }

    override fun close() = landmarker.close()
}
