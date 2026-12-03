package tech.akbo.inkcast

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class ServerAddressTest {
    @Test
    fun `takes a bare host and the default port`() {
        assertEquals("ws://192.168.0.97:8686/phone", ServerAddress.parse("192.168.0.97")?.url)
    }

    @Test
    fun `takes host and port`() {
        val address = ServerAddress.parse(" 192.168.0.97:9000 ")
        assertEquals("ws://192.168.0.97:9000/phone", address?.url)
        assertEquals("192.168.0.97:9000", address?.label)
    }

    @Test
    fun `takes a full url`() {
        assertEquals("ws://studio.local:8686/phone", ServerAddress.parse("ws://studio.local:8686/phone")?.url)
        assertEquals("ws://studio.local:8686/phone", ServerAddress.parse("WS://studio.local/")?.url)
    }

    @Test
    fun `takes an ipv6 address in brackets`() {
        assertEquals("ws://[fe80::1]:8686/phone", ServerAddress.parse("[fe80::1]")?.url)
        assertEquals("ws://[fe80::1]:9000/phone", ServerAddress.parse("ws://[fe80::1]:9000/phone")?.url)
    }

    @Test
    fun `refuses what isn't an address`() {
        for (text in listOf("", "   ", "wss://studio.local", "http://studio.local", "studio local", "host:", "host:0",
            "host:70000", "host:port", "a..b", "[fe80::1", "fe80::1", "host/a b", "user@host")) {
            assertNull(text, ServerAddress.parse(text))
        }
    }
}
