package io.github.fusionlivestudio.camera.call

/** The order of the codecs in the phone's offer: the host takes the first it decodes. */
object CodecOrder {
    /**
     * The picture's codec: H.264 when this phone encodes it in hardware (the host decodes it,
     * and sends Program back as VP8), else VP8, which the host decodes everywhere.
     */
    fun videoCodec(hardwareH264: Boolean): String = if (hardwareH264) "H264" else "VP8"

    /**
     * The codecs named [name] first, and of H.264 those with packetization-mode=1 before the
     * others (the host decodes only that mode); the rest after them, in their order.
     */
    fun <T> withFirst(
        codecs: List<T>,
        name: String,
        nameOf: (T) -> String,
        parametersOf: (T) -> Map<String, String>,
    ): List<T> {
        val (named, rest) = codecs.partition { nameOf(it).equals(name, ignoreCase = true) }
        val (wanted, other) = named.partition { parametersOf(it)["packetization-mode"] != "0" }
        return wanted + other + rest
    }
}
