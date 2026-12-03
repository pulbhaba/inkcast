package tech.akbo.inkcast

import java.nio.ByteBuffer

/**
 * The messages the phone sends on the server's `/phone` WebSocket, as protocol/README.md describes them. The JSON
 * holds only numbers and the fixed pairing token, so it is written by hand: Android's `org.json` is a stub in unit
 * tests, and a JSON library would be a dependency for three one-line objects.
 */
object PhoneMessages {
    /** Until pairing arrives in milestone 5 the server takes any token; the apps send this one. */
    const val PAIRING_TOKEN = "lan"

    /** The server refuses a binary message over 1 MiB. */
    const val MAX_FRAME_BYTES = 1024 * 1024

    /** How often the phone says it is still there; the server gives up after 15 s without a heartbeat. */
    const val HEARTBEAT_SECONDS = 5L

    fun hello(): String = """{"type":"hello","pairingToken":"$PAIRING_TOKEN"}"""

    fun heartbeat(sentAt: Long): String = """{"type":"heartbeat","sentAt":$sentAt}"""

    fun frameHeader(seq: Int, capturedAt: Long): String = """{"type":"frame","seq":$seq,"capturedAt":$capturedAt}"""

    /** One binary message: the header's length as 4 big-endian bytes, the header JSON, then the JPEG. */
    fun frame(seq: Int, capturedAt: Long, jpeg: ByteArray): ByteArray {
        val header = frameHeader(seq, capturedAt).toByteArray(Charsets.UTF_8)
        return ByteBuffer.allocate(4 + header.size + jpeg.size)
            .putInt(header.size)
            .put(header)
            .put(jpeg)
            .array()
    }
}
