package io.github.fusionlivestudio.camera.guest

import java.net.URI

/**
 * A guest link of Fusion Live Studio: `https://host:port/guest/<token>`, as the remote guest
 * input's dialog on the desktop shows it. The token (22 characters, base64url) is the secret:
 * whoever has the link can join as that input's guest, so it is never logged in full
 * ([forLog]).
 */
data class GuestLink(val host: String, val port: Int, val token: String) {

    /** The address of the guest page; the app's requests go below it. */
    val base: String
        get() = "https://${hostForUrl()}:$port/guest/$token"

    /** Where the certificate of the host is remembered (see [PinnedCertificates]). */
    val endpoint: String
        get() = "${hostForUrl()}:$port"

    /** The link with its token cut short, for logs and messages. */
    fun forLog(): String = "https://${hostForUrl()}:$port/guest/${token.take(3)}…"

    private fun hostForUrl(): String = if (host.contains(':')) "[$host]" else host

    companion object {
        const val DEFAULT_PORT = 7443
        private const val TOKEN_LENGTH = 22
        private val TOKEN = Regex("^[A-Za-z0-9_-]{$TOKEN_LENGTH}$")

        fun isToken(token: String): Boolean = TOKEN.matches(token)

        /**
         * Reads a guest link from text: typed, pasted or shared from another app (a chat
         * message with words around the link). Returns null when the text has no guest link.
         */
        fun parse(text: String): GuestLink? {
            val candidate = Regex("https://\\S+").findAll(text)
                .map { it.value.trimEnd('.', ',', ')', ']', '>', '"', '\'') }
                .firstOrNull { it.contains("/guest/") } ?: return null
            val uri = try {
                URI(candidate)
            } catch (_: Exception) {
                return null
            }
            if (!uri.scheme.equals("https", ignoreCase = true)) return null
            val host = uri.host?.removePrefix("[")?.removeSuffix("]")
            if (host.isNullOrEmpty()) return null
            val parts = (uri.rawPath ?: "").split('/').filter { it.isNotEmpty() }
            if (parts.size != 2 || parts[0] != "guest" || !isToken(parts[1])) return null
            val port = if (uri.port == -1) 443 else uri.port
            return GuestLink(host, port, parts[1])
        }
    }
}
