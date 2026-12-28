package io.github.fusionlivestudio.camera.call

/**
 * The picture this phone sends, from what the host asks for.
 *
 * WebRTC starts its bandwidth estimate low (a few hundred kbit/s) and makes the picture smaller
 * to fit it, then raises both slowly. In a check at 1080p over Wi-Fi (2026-12-28) the host
 * received 320x180 for half a minute and 1920x1080 only after a minute. Starting the estimate
 * at a share of the host's maximum brings the chosen size within seconds.
 */
object VideoQuality {
    /** Share of the host's maximum bit rate the estimate starts at. */
    private const val START_SHARE_PERCENT = 60

    /** Below this the start is not raised: WebRTC's own start is about as much. */
    private const val MIN_START_BPS = 300_000

    /** The bit rate the estimate starts at, or null to leave WebRTC's own start. */
    fun startBitrate(maxBitrate: Int): Int? {
        if (maxBitrate <= 0) return null
        val start = (maxBitrate.toLong() * START_SHARE_PERCENT / 100).toInt()
        return if (start > MIN_START_BPS) start else null
    }
}
