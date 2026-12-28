package io.github.fusionlivestudio.camera.call

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class SdpTest {
    private val offer = listOf(
        "v=0",
        "m=video 9 UDP/TLS/RTP/SAVPF 96",
        "a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time",
        "a=extmap:3 urn:3gpp:video-orientation",
        "a=rtpmap:96 VP8/90000",
        "m=audio 9 UDP/TLS/RTP/SAVPF 111",
        "a=rtpmap:111 opus/48000/2",
        "",
    ).joinToString("\r\n")

    @Test
    fun videoOrientationIsTakenOutAndTheRestKept() {
        val changed = Sdp.withoutVideoOrientation(offer)
        assertFalse(changed.contains("video-orientation"))
        assertTrue(changed.contains("a=extmap:2 http://www.webrtc.org/experiments/rtp-hdrext/abs-send-time\r\n"))
        assertTrue(changed.endsWith("a=rtpmap:111 opus/48000/2\r\n"))
        assertEquals(offer.split("\r\n").size - 1, changed.split("\r\n").size)
    }

    @Test
    fun anOfferWithoutItStaysTheSame() {
        val plain = offer.replace("a=extmap:3 urn:3gpp:video-orientation\r\n", "")
        assertEquals(plain, Sdp.withoutVideoOrientation(plain))
        val unix = plain.replace("\r\n", "\n")
        assertEquals(unix, Sdp.withoutVideoOrientation(unix))
    }
}
