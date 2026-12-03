package app.inkcast.capture

import android.content.Context
import android.hardware.camera2.CaptureRequest
import android.util.Size
import androidx.annotation.OptIn
import androidx.camera.camera2.interop.Camera2CameraControl
import androidx.camera.camera2.interop.CaptureRequestOptions
import androidx.camera.camera2.interop.ExperimentalCamera2Interop
import androidx.camera.core.Camera
import androidx.camera.core.CameraSelector
import androidx.camera.core.FocusMeteringAction
import androidx.camera.core.ImageAnalysis
import androidx.camera.core.ImageProxy
import androidx.camera.core.Preview
import androidx.camera.core.SurfaceOrientedMeteringPointFactory
import androidx.camera.core.resolutionselector.AspectRatioStrategy
import androidx.camera.core.resolutionselector.ResolutionSelector
import androidx.camera.core.resolutionselector.ResolutionStrategy
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.camera.view.PreviewView
import androidx.core.content.ContextCompat
import androidx.lifecycle.LifecycleOwner
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors

/**
 * The back camera: a preview, and an analysis stream that hands each frame to `onFrame` on a background thread.
 * Both are 4:3 from the full sensor, so the preview shows exactly what the analysis sees.
 */
class CameraSession(private val context: Context, private val lifecycleOwner: LifecycleOwner) {
    private val analysisThread: ExecutorService = Executors.newSingleThreadExecutor()
    private var camera: Camera? = null

    fun bind(previewView: PreviewView, onFrame: (ImageProxy) -> Unit) {
        val providerFuture = ProcessCameraProvider.getInstance(context)
        providerFuture.addListener({
            val fourByThree = ResolutionSelector.Builder()
                .setAspectRatioStrategy(AspectRatioStrategy.RATIO_4_3_FALLBACK_AUTO_STRATEGY)
            val preview = Preview.Builder().setResolutionSelector(fourByThree.build()).build()
            preview.setSurfaceProvider(previewView.surfaceProvider)
            // Large enough that a page filling most of the frame still flattens to about 1600 px.
            val analysis = ImageAnalysis.Builder()
                .setResolutionSelector(
                    fourByThree.setResolutionStrategy(
                        ResolutionStrategy(Size(2560, 1920), ResolutionStrategy.FALLBACK_RULE_CLOSEST_LOWER_THEN_HIGHER),
                    ).build(),
                )
                .setBackpressureStrategy(ImageAnalysis.STRATEGY_KEEP_ONLY_LATEST)
                .build()
            analysis.setAnalyzer(analysisThread) { frame -> frame.use(onFrame) }
            val provider = providerFuture.get()
            provider.unbindAll()
            camera = provider.bindToLifecycle(lifecycleOwner, CameraSelector.DEFAULT_BACK_CAMERA, preview, analysis)
        }, ContextCompat.getMainExecutor(context))
    }

    /** Locks exposure and white balance, and focuses once on the middle of the frame and holds it there. */
    @OptIn(ExperimentalCamera2Interop::class)
    fun lock() {
        val control = camera?.cameraControl ?: return
        Camera2CameraControl.from(control).setCaptureRequestOptions(
            CaptureRequestOptions.Builder()
                .setCaptureRequestOption(CaptureRequest.CONTROL_AE_LOCK, true)
                .setCaptureRequestOption(CaptureRequest.CONTROL_AWB_LOCK, true)
                .build(),
        )
        val middle = SurfaceOrientedMeteringPointFactory(1f, 1f).createPoint(0.5f, 0.5f)
        control.startFocusAndMetering(
            FocusMeteringAction.Builder(middle, FocusMeteringAction.FLAG_AF).disableAutoCancel().build(),
        )
    }

    @OptIn(ExperimentalCamera2Interop::class)
    fun unlock() {
        val control = camera?.cameraControl ?: return
        Camera2CameraControl.from(control).clearCaptureRequestOptions()
        control.cancelFocusAndMetering()
    }

    fun close() = analysisThread.shutdown()
}
