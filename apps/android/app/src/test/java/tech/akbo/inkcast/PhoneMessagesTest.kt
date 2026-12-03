package tech.akbo.inkcast

import java.io.File
import java.nio.ByteBuffer
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Test

class PhoneMessagesTest {
    @Test
    fun `hello carries the lan pairing token`() {
        assertEquals("""{"type":"hello","pairingToken":"lan"}""", PhoneMessages.hello())
        assertSameShape("hello.json", PhoneMessages.hello())
    }

    @Test
    fun `heartbeat carries when it was sent`() {
        assertEquals("""{"type":"heartbeat","sentAt":1796263201500}""", PhoneMessages.heartbeat(1796263201500))
        assertSameShape("heartbeat.json", PhoneMessages.heartbeat(1796263201500))
    }

    @Test
    fun `frame header has exactly the protocol's fields`() {
        assertSameShape("frame.json", PhoneMessages.frameHeader(12, 1796263200000))
    }

    @Test
    fun `frame is a big-endian header length, the header, then the jpeg`() {
        val jpeg = byteArrayOf(0xFF.toByte(), 0xD8.toByte(), 1, 2, 0xFF.toByte(), 0xD9.toByte())
        val message = PhoneMessages.frame(12, 1796263200000, jpeg)
        val header = """{"type":"frame","seq":12,"capturedAt":1796263200000}""".toByteArray()
        assertArrayEquals(byteArrayOf(0, 0, 0, header.size.toByte()), message.copyOfRange(0, 4))
        assertEquals(header.size, ByteBuffer.wrap(message).int)
        assertArrayEquals(header, message.copyOfRange(4, 4 + header.size))
        assertArrayEquals(jpeg, message.copyOfRange(4 + header.size, message.size))
    }

    /** Same keys, same `type`, and strings and integers in the same places as the protocol's example. */
    private fun assertSameShape(example: String, json: String) {
        val expected = fields(examples().resolve(example).readText())
        val actual = fields(json)
        assertEquals(expected.keys, actual.keys)
        assertEquals(expected["type"], actual["type"])
        assertEquals(expected.mapValues { it.value.startsWith("\"") }, actual.mapValues { it.value.startsWith("\"") })
    }

    /** The fields of a flat JSON object of strings and integers, each value as written. */
    private fun fields(json: String): Map<String, String> {
        val body = json.trim().removePrefix("{").removeSuffix("}")
        val field = Regex("""\s*"(\w+)"\s*:\s*("[^"\\]*"|-?\d+)\s*""")
        return body.split(',').associate {
            val match = field.matchEntire(it) ?: throw AssertionError("not a flat field: $it")
            match.groupValues[1] to match.groupValues[2]
        }
    }

    /** protocol/examples/phone-message, found from the test's working directory up. */
    private fun examples(): File = generateSequence(File("").absoluteFile) { it.parentFile }
        .map { it.resolve("protocol/examples/phone-message") }
        .first { it.isDirectory }
}
