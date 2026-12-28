package io.github.fusionlivestudio.camera.guest

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class GuestLinkTest {
    private val token = "AbCdEfGhIjKlMnOpQrSt_-"

    @Test
    fun readsALinkAsTheHostShowsIt() {
        val link = GuestLink.parse("https://192.0.2.10:7443/guest/$token")!!
        assertEquals("192.0.2.10", link.host)
        assertEquals(7443, link.port)
        assertEquals(token, link.token)
        assertEquals("https://192.0.2.10:7443/guest/$token", link.base)
        assertEquals("192.0.2.10:7443", link.endpoint)
    }

    @Test
    fun findsTheLinkInAChatMessage() {
        val link = GuestLink.parse("Join the show: https://10.0.0.5:7443/guest/$token. See you!")
        assertEquals(token, link?.token)
    }

    @Test
    fun keepsIpv6HostsInBrackets() {
        val link = GuestLink.parse("https://[fe80::1]:7443/guest/$token")!!
        assertEquals("fe80::1", link.host)
        assertEquals("https://[fe80::1]:7443/guest/$token", link.base)
    }

    @Test
    fun takesPort443WhenNoneIsGiven() {
        assertEquals(443, GuestLink.parse("https://host.local/guest/$token")?.port)
    }

    @Test
    fun refusesWhatIsNotAGuestLink() {
        assertNull(GuestLink.parse(""))
        assertNull(GuestLink.parse("http://192.0.2.10:7443/guest/$token")) // not https
        assertNull(GuestLink.parse("https://192.0.2.10:7443/other/$token"))
        assertNull(GuestLink.parse("https://192.0.2.10:7443/guest/short"))
        assertNull(GuestLink.parse("https://192.0.2.10:7443/guest/$token/offer"))
        assertNull(GuestLink.parse("https://192.0.2.10:7443/guest/AbCdEfGhIjKlMnOpQrSt+/"))
    }

    @Test
    fun neverShowsTheWholeTokenInLogs() {
        val shown = GuestLink.parse("https://192.0.2.10:7443/guest/$token")!!.forLog()
        assertFalse(shown.contains(token))
        assertTrue(shown.endsWith("/guest/AbC…"))
    }
}
