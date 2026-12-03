package tech.akbo.inkcast

/**
 * The server's phone WebSocket, from what was typed into the app: `192.168.0.97`, `192.168.0.97:8686` or a full
 * `ws://192.168.0.97:8686/phone`. Only plain `ws://` until milestone 5 brings TLS.
 */
data class ServerAddress(val host: String, val port: Int, val path: String) {
    /** Host and port as the app shows them. */
    val label: String get() = "${if (':' in host) "[$host]" else host}:$port"

    val url: String get() = "ws://$label$path"

    companion object {
        const val DEFAULT_PORT = 8686
        private const val DEFAULT_PATH = "/phone"
        private const val SCHEME = "ws://"
        private val HOST = Regex("[A-Za-z0-9-]+(\\.[A-Za-z0-9-]+)*")
        private val IPV6_HOST = Regex("[0-9A-Fa-f:.]+")
        private val PORT = Regex("[0-9]{1,5}")
        private val PATH = Regex("(/[A-Za-z0-9._~-]*)+")

        /** The address in `text`, or null when it isn't one. */
        fun parse(text: String): ServerAddress? {
            var rest = text.trim()
            if (rest.startsWith(SCHEME, ignoreCase = true)) {
                rest = rest.substring(SCHEME.length)
            } else if ("://" in rest) {
                return null
            }
            val slash = rest.indexOf('/')
            val authority = if (slash < 0) rest else rest.substring(0, slash)
            val path = if (slash < 0 || rest.length == slash + 1) DEFAULT_PATH else rest.substring(slash)
            if (!PATH.matches(path)) {
                return null
            }
            val host: String
            val portText: String?
            if (authority.startsWith("[")) {
                val close = authority.indexOf(']')
                if (close < 0) {
                    return null
                }
                host = authority.substring(1, close)
                val after = authority.substring(close + 1)
                if (!IPV6_HOST.matches(host) || (after.isNotEmpty() && !after.startsWith(":"))) {
                    return null
                }
                portText = after.removePrefix(":").takeIf { after.isNotEmpty() }
            } else {
                val parts = authority.split(':')
                if (parts.size > 2) {
                    return null
                }
                host = parts[0]
                portText = parts.getOrNull(1)
                if (!HOST.matches(host)) {
                    return null
                }
            }
            val port = when {
                portText == null -> DEFAULT_PORT
                PORT.matches(portText) -> portText.toInt().takeIf { it in 1..65535 } ?: return null
                else -> return null
            }
            return ServerAddress(host, port, path)
        }
    }
}
