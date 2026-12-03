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
    val intervalSeconds: Int = 2,
    val quad: PageQuad = PageQuad.DEFAULT,
    /** Width over height of the upright camera image; 3:4 until the first frame says otherwise. */
    val imageAspect: Float = 3f / 4f,
    val session: String? = null,
    val framesSaved: Int = 0,
    val framesSent: Int = 0,
    val status: String = "Drag the corners onto the page, then start.",
)

/**
 * Runs one tick every `intervalSeconds` while capturing: flattens the page, checks it with the `StabilityGate` and
 * sends the pages it lets through to the server, saving them too. Ticks run on the camera's analysis thread; the
 * state is read on the main thread.
 */
class CaptureController(
    private val hands: HandDetector,
    private val uploader: FrameUploader,
    private val openStore: (session: String) -> FrameStore,
) {
    private val gate = StabilityGate()
    private val mutableState = MutableStateFlow(CaptureState())
    val state: StateFlow<CaptureState> = mutableState.asStateFlow()

    // Ticks use these on the analysis thread; start() and newSession() set them on the main thread.
    @Volatile private var store: FrameStore? = null
    @Volatile private var previous: Thumb? = null
    @Volatile private var lastSaved: Thumb? = null
    @Volatile private var nextTickAt = 0L

    /** Pages the gate has let through this session, which numbers each frame message. */
    @Volatile private var pages = 0

    val frames: List<Uri> get() = store?.frames.orEmpty()

    init {
        // The server on the other end may have an empty board, so the page goes again even if it hasn't changed.
        uploader.onOpen = { lastSaved = null }
    }

    fun moveCorner(index: Int, to: Corner) = mutableState.update { it.copy(quad = it.quad.moved(index, to)) }

    fun setInterval(seconds: Int) = mutableState.update { it.copy(intervalSeconds = seconds) }

    fun start() {
        if (store == null) {
            val session = LocalDateTime.now().format(DateTimeFormatter.ofPattern("yyyyMMdd-HHmmss"))
            store = openStore(session)
            mutableState.update { it.copy(session = session) }
        }
        previous = null
        nextTickAt = 0L
        mutableState.update { it.copy(capturing = true, status = "Watching the page.") }
    }

    fun pause() = mutableState.update { it.copy(capturing = false, status = "Paused.") }

    /** Ends the session; the next start begins a new folder of frames. Only while paused. */
    fun newSession() {
        store = null
        previous = null
        lastSaved = null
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

    /** Called for every camera frame; does nothing unless a tick is due. `upright` makes the frame's bitmap. */
    fun onFrame(nowMillis: Long, imageWidth: Int, imageHeight: Int, upright: () -> Bitmap) {
        val aspect = imageWidth.toFloat() / imageHeight
        if (state.value.imageAspect != aspect) {
            mutableState.update { it.copy(imageAspect = aspect) }
        }
        val current = state.value
        val store = store
        if (!current.capturing || store == null || nowMillis < nextTickAt) {
            return
        }
        nextTickAt = nowMillis + current.intervalSeconds * 1000L
        val capturedAt = System.currentTimeMillis()
        val image = upright()
        val page = PageImages.flatten(image, current.quad)
            ?: return setStatus("The corners don't outline a page; pause and move them.")
        val thumb = PageImages.thumb(page)
        val result = gate.decide(previous, thumb, lastSaved, hands.handOverPage(image, current.quad))
        previous = thumb
        when (result) {
            GateResult.HAND_OVER_PAGE -> setStatus("Hand over the page.")
            GateResult.PAGE_CHANGING -> setStatus("Page changing.")
            GateResult.UNCHANGED -> setStatus("No new ink.")
            GateResult.SEND -> deliver(store, page, thumb, capturedAt)
        }
    }

    /** Sends the page when connected, dropping it otherwise, and saves it either way. */
    private fun deliver(store: FrameStore, page: Bitmap, thumb: Thumb, capturedAt: Long) {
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
        lastSaved = thumb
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
}
