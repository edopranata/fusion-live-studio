package io.github.fusionlivestudio.camera.scan

import androidx.camera.core.ImageAnalysis
import androidx.camera.core.ImageProxy
import io.github.fusionlivestudio.camera.guest.GuestLink
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Looks at the camera's pictures (on the analysis thread) until one holds a guest link, then
 * hands it over once. QR codes of anything else are passed by.
 */
class QrAnalyzer(private val onLink: (GuestLink) -> Unit) : ImageAnalysis.Analyzer {
    private val decoder = QrDecoder()
    private val found = AtomicBoolean(false)
    private var buffer = ByteArray(0)

    override fun analyze(image: ImageProxy) {
        image.use {
            if (found.get()) return
            val plane = it.planes[0]
            val data = plane.buffer
            data.rewind()
            if (buffer.size != data.remaining()) buffer = ByteArray(data.remaining())
            data.get(buffer)
            val text = decoder.decode(buffer, it.width, it.height, plane.rowStride) ?: return
            val link = GuestLink.parse(text) ?: return
            if (found.compareAndSet(false, true)) onLink(link)
        }
    }
}
