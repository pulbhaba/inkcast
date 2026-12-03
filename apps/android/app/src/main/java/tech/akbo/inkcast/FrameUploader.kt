package tech.akbo.inkcast

import java.util.concurrent.Executors
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.TimeUnit
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.Response
import okhttp3.WebSocket
import okhttp3.WebSocketListener
import okio.ByteString.Companion.toByteString

enum class Connection {
    NOT_CONNECTED,
    CONNECTING,
    CONNECTED,

    /** The last attempt failed or the connection dropped; another attempt follows. */
    UNREACHABLE,

    /** The server closed the connection for another phone's hello, so this one stops trying. */
    REPLACED,
}

data class UploadState(val connection: Connection = Connection.NOT_CONNECTED, val server: String? = null)

/**
 * Keeps a WebSocket open to the server's `/phone` endpoint while capturing, as `fake-phone` does: `hello` first,
 * a heartbeat every 5 s, and each page as one binary frame message. It reconnects after 1 s, doubling to 30 s, and
 * drops pages while disconnected rather than queueing them, as a later page holds all their ink. `send` runs on
 * the camera's analysis thread, `connect` and `disconnect` on the main thread, and OkHttp's callbacks on its own,
 * so every field is guarded by this object's lock.
 */
class FrameUploader(private val client: OkHttpClient) {
    private val mutableState = MutableStateFlow(UploadState())
    val state: StateFlow<UploadState> = mutableState.asStateFlow()

    /**
     * Called on OkHttp's thread each time a connection opens. The server may be new or restarted, with an empty board,
     * or pages may have been dropped while disconnected: either way the page should go again.
     */
    @Volatile var onOpen: (() -> Unit)? = null

    private val timer = Executors.newSingleThreadScheduledExecutor { task ->
        Thread(task, "inkcast-uploader").apply { isDaemon = true }
    }

    private var address: ServerAddress? = null
    private var socket: WebSocket? = null
    private var open = false
    private var retryDelayMillis = FIRST_RETRY_MILLIS
    private var retry: ScheduledFuture<*>? = null
    private var heartbeat: ScheduledFuture<*>? = null

    @Synchronized
    fun connect(address: ServerAddress) {
        disconnect()
        this.address = address
        retryDelayMillis = FIRST_RETRY_MILLIS
        mutableState.value = UploadState(Connection.CONNECTING, address.label)
        openSocket(address)
    }

    @Synchronized
    fun disconnect() {
        val closing = socket
        address = null
        dropSocket()
        retry?.cancel(false)
        retry = null
        mutableState.value = UploadState()
        closing?.close(NORMAL_CLOSURE, "paused")
    }

    /** Sends a page; false when it was dropped because there is no open connection or it is too big. */
    @Synchronized
    fun send(seq: Int, capturedAt: Long, jpeg: ByteArray): Boolean {
        val socket = socket?.takeIf { open } ?: return false
        val message = PhoneMessages.frame(seq, capturedAt, jpeg)
        return message.size <= PhoneMessages.MAX_FRAME_BYTES && socket.send(message.toByteString())
    }

    /** Disconnects for good, when the activity goes. */
    fun close() {
        disconnect()
        timer.shutdownNow()
    }

    private fun openSocket(address: ServerAddress) {
        val request = try {
            Request.Builder().url(address.url).build()
        } catch (error: IllegalArgumentException) {
            mutableState.value = UploadState(Connection.UNREACHABLE, address.label)
            return
        }
        socket = client.newWebSocket(request, Listener())
    }

    private fun dropSocket() {
        heartbeat?.cancel(false)
        heartbeat = null
        socket = null
        open = false
    }

    /** Called with the lock held when the current socket fails or closes. */
    private fun lost(replaced: Boolean) {
        val address = address ?: return
        dropSocket()
        if (replaced) {
            this.address = null
            mutableState.value = UploadState(Connection.REPLACED, address.label)
            return
        }
        mutableState.value = UploadState(Connection.UNREACHABLE, address.label)
        val delay = retryDelayMillis
        retryDelayMillis = (retryDelayMillis * 2).coerceAtMost(MAX_RETRY_MILLIS)
        retry = timer.schedule({ reconnect(address) }, delay, TimeUnit.MILLISECONDS)
    }

    @Synchronized
    private fun reconnect(address: ServerAddress) {
        if (this.address === address && socket == null) {
            openSocket(address)
        }
    }

    @Synchronized
    private fun beat(webSocket: WebSocket) {
        if (webSocket === socket) {
            webSocket.send(PhoneMessages.heartbeat(System.currentTimeMillis()))
        }
    }

    /** One per socket, so callbacks from a socket that has since been dropped are ignored. */
    private inner class Listener : WebSocketListener() {
        override fun onOpen(webSocket: WebSocket, response: Response) {
            synchronized(this@FrameUploader) { opened(webSocket) }
        }

        override fun onClosing(webSocket: WebSocket, code: Int, reason: String) {
            webSocket.close(NORMAL_CLOSURE, null)
            closed(webSocket, code)
        }

        override fun onClosed(webSocket: WebSocket, code: Int, reason: String) {
            closed(webSocket, code)
        }

        override fun onFailure(webSocket: WebSocket, t: Throwable, response: Response?) {
            synchronized(this@FrameUploader) {
                if (webSocket === socket) {
                    lost(replaced = false)
                }
            }
        }

        private fun opened(webSocket: WebSocket) {
            val address = address
            if (webSocket !== socket || address == null) {
                return
            }
            webSocket.send(PhoneMessages.hello())
            open = true
            retryDelayMillis = FIRST_RETRY_MILLIS
            heartbeat = timer.scheduleAtFixedRate(
                { beat(webSocket) },
                0,
                PhoneMessages.HEARTBEAT_SECONDS,
                TimeUnit.SECONDS,
            )
            mutableState.value = UploadState(Connection.CONNECTED, address.label)
            onOpen?.invoke()
        }

        private fun closed(webSocket: WebSocket, code: Int) {
            synchronized(this@FrameUploader) {
                if (webSocket === socket) {
                    // The server closes normally only when another phone's hello replaces this connection.
                    lost(replaced = code == NORMAL_CLOSURE)
                }
            }
        }
    }

    private companion object {
        const val NORMAL_CLOSURE = 1000
        const val FIRST_RETRY_MILLIS = 1000L
        const val MAX_RETRY_MILLIS = 30_000L
    }
}
