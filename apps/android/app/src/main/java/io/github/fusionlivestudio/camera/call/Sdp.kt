package io.github.fusionlivestudio.camera.call

/** Changes to the phone's offer before it goes to the host. */
object Sdp {
    private const val VIDEO_ORIENTATION = "urn:3gpp:video-orientation"

    /**
     * The offer without the video orientation header extension. The host does not turn the
     * picture by it, so the phone turns the picture itself (upright when held upright) when
     * the extension is not agreed.
     */
    fun withoutVideoOrientation(sdp: String): String {
        val lineEnd = if (sdp.contains("\r\n")) "\r\n" else "\n"
        return sdp.split(lineEnd)
            .filterNot { it.startsWith("a=extmap:") && it.contains(VIDEO_ORIENTATION) }
            .joinToString(lineEnd)
    }
}
