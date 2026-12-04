package tech.akbo.inkcast

import android.graphics.Bitmap
import android.net.Uri
import java.io.IOException
import java.time.LocalDateTime
import java.time.format.DateTimeFormatter
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update

data class CaptureState(
    val capturing: Boolean = false,
    val intervalSeconds: Int = 1,
    val quad: PageQuad = PageQuad.DEFAULT,
    /** Width over height of the upright camera image; 3:4 until the first frame says otherwise. */
    val imageAspect: Float = 3f / 4f,
    val session: String? = null,
    val framesSaved: Int = 0,
    val framesSent: Int = 0,
    val status: String = "Drag the corners onto the page, then start.",
)

/**
 * Looks at the page every `LOOK_MILLIS` while capturing: flattens it, lets the `StabilityGate` decide whether new ink
 * has settled, and sends the pages it lets through to the server, saving them too. `intervalSeconds` is the shortest
 * time between two pages. Looks run on the camera's analysis thread; the state is read on the main thread.
 */
class CaptureController(
    private val hands: HandDetector,
    private val uploader: FrameUploader,
    private val openStore: (session: String) -> FrameStore,
) {
    private val gate = StabilityGate()
    private val mutableState = MutableStateFlow(CaptureState())
    val state: StateFlow<CaptureState> = mutableState.asStateFlow()

    // Looks use these on the analysis thread; start() and newSession() set them on the main thread.
    @Volatile private var store: FrameStore? = null
    @Volatile private var nextLookAt = 0L

    /** Set on the main thread for the analysis thread to restart the gate at its next look. */
    @Volatile private var restartGate = false

    /** Pages the gate has let through this session, which numbers each frame message. */
    @Volatile private var pages = 0

    val frames: List<Uri> get() = store?.frames.orEmpty()

    init {
        // The server on the other end may have an empty board, so the page goes again even if it hasn't changed.
        uploader.onOpen = { gate.forgetSent() }
    }

    fun moveCorner(index: Int, to: Corner) = mutableState.update { it.copy(quad = it.quad.moved(index, to)) }

    fun setInterval(seconds: Int) {
        gate.minGapMillis = seconds * 1000L
        mutableState.update { it.copy(intervalSeconds = seconds) }
    }

    fun start() {
        if (store == null) {
            val session = LocalDateTime.now().format(DateTimeFormatter.ofPattern("yyyyMMdd-HHmmss"))
            store = openStore(session)
            mutableState.update { it.copy(session = session) }
        }
        restartGate = true
        nextLookAt = 0L
        mutableState.update { it.copy(capturing = true, status = "Watching the page.") }
    }

    fun pause() = mutableState.update { it.copy(capturing = false, status = "Paused.") }

    /** Ends the session; the next start begins a new folder of frames. Only while paused. */
    fun newSession() {
        store = null
        restartGate = true
        gate.forgetSent()
        pages = 0
        mutableState.update {
            it.copy(
                session = null,
                framesSaved = 0,
                framesSent = 0,
                status = "Drag the corners onto the page, then start.",
            )
        }
    }

    /** Called for every camera frame; does nothing unless a look is due. `upright` makes the frame's bitmap. */
    fun onFrame(nowMillis: Long, imageWidth: Int, imageHeight: Int, upright: () -> Bitmap) {
        val aspect = imageWidth.toFloat() / imageHeight
        if (state.value.imageAspect != aspect) {
            mutableState.update { it.copy(imageAspect = aspect) }
        }
        val current = state.value
        val store = store
        if (!current.capturing || store == null || nowMillis < nextLookAt) {
            return
        }
        nextLookAt = nowMillis + LOOK_MILLIS
        if (restartGate) {
            restartGate = false
            gate.restart()
        }
        val capturedAt = System.currentTimeMillis()
        val image = upright()
        val page = PageImages.flatten(image, current.quad)
            ?: return setStatus("The corners don't outline a page; pause and move them.")
        val thumb = PageImages.thumb(page)
        when (gate.look(nowMillis, thumb) { hands.handOverPage(image, current.quad) }) {
            GateResult.HAND_OVER_PAGE -> setStatus("Hand over the page.")
            GateResult.PAGE_CHANGING -> setStatus("Page changing.")
            GateResult.UNCHANGED -> setStatus("No new ink.")
            GateResult.TOO_SOON -> setStatus("New ink; sending shortly.")
            GateResult.SEND -> deliver(store, page, thumb, nowMillis, capturedAt)
        }
    }

    /** Sends the page when connected, dropping it otherwise, and saves it either way. */
    private fun deliver(store: FrameStore, page: Bitmap, thumb: Thumb, nowMillis: Long, capturedAt: Long) {
        val jpeg = PageImages.jpeg(page)
        val seq = ++pages
        val sent = uploader.send(seq, capturedAt, jpeg)
        val saveError = try {
            store.save(jpeg)
            null
        } catch (error: IOException) {
            error.message ?: "unknown error"
        }
        if (!sent && saveError != null) {
            return setStatus("Couldn't save the frame: $saveError")
        }
        gate.sent(thumb, nowMillis)
        val saved = store.frames.size
        val status = when {
            saveError != null -> "Sent frame $seq; couldn't save it: $saveError"
            sent -> "Sent frame $seq."
            else -> "Saved frame $saved."
        }
        mutableState.update {
            it.copy(framesSaved = saved, framesSent = it.framesSent + if (sent) 1 else 0, status = status)
        }
    }

    private fun setStatus(status: String) = mutableState.update { it.copy(status = status) }

    private companion object {
        /** Often enough to send soon after the pen lifts, seldom enough to leave the analysis thread mostly idle. */
        const val LOOK_MILLIS = 250L
    }
}
