package io.github.fusionlivestudio.camera.call

import org.junit.Assert.assertEquals
import org.junit.Test

class CodecOrderTest {
    private data class Codec(val name: String, val parameters: Map<String, String> = emptyMap())

    private val offered = listOf(
        Codec("VP8"),
        Codec("H264", mapOf("packetization-mode" to "0", "profile-level-id" to "42e01f")),
        Codec("H264", mapOf("packetization-mode" to "1", "profile-level-id" to "42e01f")),
        Codec("VP9"),
        Codec("rtx"),
    )

    private fun order(name: String) = CodecOrder.withFirst(offered, name, { it.name }, { it.parameters })

    @Test
    fun hardwareH264GoesFirstAndVp8WithoutIt() {
        assertEquals("H264", CodecOrder.videoCodec(hardwareH264 = true))
        assertEquals("VP8", CodecOrder.videoCodec(hardwareH264 = false))
    }

    @Test
    fun h264WithPacketizationModeOneComesFirst() {
        val ordered = order("H264")
        assertEquals(listOf("H264", "H264", "VP8", "VP9", "rtx"), ordered.map { it.name })
        assertEquals("1", ordered[0].parameters["packetization-mode"])
        assertEquals("0", ordered[1].parameters["packetization-mode"])
    }

    @Test
    fun vp8FirstKeepsTheRestInOrder() {
        assertEquals(offered, order("VP8"))
        assertEquals(listOf("VP9", "VP8", "H264", "H264", "rtx"), order("vp9").map { it.name })
    }
}
