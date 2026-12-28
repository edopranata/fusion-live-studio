package io.github.fusionlivestudio.camera.guest

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test
import java.security.cert.CertificateException

class GuestApiTest {

    @Test
    fun readsTheHostsAnswer() {
        // As GuestServer::handle in apps/desktop/src/guest/guest_server.cpp writes it.
        val answer = GuestApi.parseAnswer(
            """{"sdp":"v=0\r\no=- 1 0 IN IP4 0.0.0.0\r\n","session":"s1","video":{"height":1080,"maxBitrate":4000000}}""",
        )
        assertTrue(answer.sdp.startsWith("v=0"))
        assertEquals("s1", answer.session)
        assertEquals(1080, answer.videoHeight)
        assertEquals(4_000_000, answer.videoMaxBitrate)
    }

    @Test
    fun anAnswerWithoutVideoSettingsKeepsTheDefaults() {
        val answer = GuestApi.parseAnswer("""{"sdp":"v=0\r\n","session":"s1"}""")
        assertEquals(0, answer.videoHeight)
        assertEquals(0, answer.videoMaxBitrate)
    }

    @Test
    fun anAnswerWithoutSdpIsAnErrorWithTheHostsMessage() {
        val error = assertThrows(GuestApiException::class.java) {
            GuestApi.parseAnswer("""{"error":"This guest link is not active."}""")
        }
        assertEquals("This guest link is not active.", error.message)
    }

    @Test
    fun readsTheStatus() {
        val status = GuestApi.parseStatus("""{"live":true,"onAir":true,"replaced":false}""")
        assertTrue(status.live)
        assertTrue(status.onAir)
        assertFalse(status.replaced)
        assertTrue(GuestApi.parseStatus("""{"live":false,"onAir":false,"replaced":true}""").replaced)
    }

    @Test
    fun fingerprintIsSha256InHexPairs() {
        val fingerprint = PinnedTrustManager.fingerprintOf("abc".toByteArray())
        assertEquals(
            "BA:78:16:BF:8F:01:CF:EA:41:41:40:DE:5D:AE:22:23:B0:03:61:A3:96:17:7A:9C:B4:10:FF:61:F2:00:15:AD",
            fingerprint,
        )
    }

    @Test
    fun aHostWithoutCertificateIsRefused() {
        val store = object : CertificateStore {
            override fun fingerprint(endpoint: String): String? = null
            override fun remember(endpoint: String, fingerprint: String) = Unit
        }
        assertThrows(CertificateException::class.java) {
            PinnedTrustManager(store, "host:7443").checkServerTrusted(emptyArray(), "ECDHE_ECDSA")
        }
    }
}
