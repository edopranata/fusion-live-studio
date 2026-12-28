package io.github.fusionlivestudio.camera.scan

import com.google.zxing.BarcodeFormat
import com.google.zxing.EncodeHintType
import com.google.zxing.qrcode.QRCodeWriter
import com.google.zxing.qrcode.decoder.ErrorCorrectionLevel
import io.github.fusionlivestudio.camera.guest.GuestLink
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test

class QrDecoderTest {
    private val link = "https://192.0.2.10:7443/guest/AbCdEfGhIjKlMnOpQrStUv"

    /** A grey camera picture with the QR code of [text] in it, rows [stride] bytes apart. */
    private fun picture(text: String, width: Int, height: Int, stride: Int, codeSide: Int): ByteArray {
        val matrix = QRCodeWriter().encode(
            text, BarcodeFormat.QR_CODE, codeSide, codeSide,
            mapOf(EncodeHintType.ERROR_CORRECTION to ErrorCorrectionLevel.M, EncodeHintType.MARGIN to 4),
        )
        val left = (width - codeSide) / 2
        val top = (height - codeSide) / 2
        val bytes = ByteArray(stride * height) { 0x70 }
        for (y in 0 until codeSide) {
            for (x in 0 until codeSide) {
                bytes[(top + y) * stride + left + x] = if (matrix[x, y]) 0x10 else 0xE0.toByte()
            }
        }
        return bytes
    }

    @Test
    fun findsTheGuestLinkInACameraPicture() {
        val text = QrDecoder().decode(picture(link, 640, 480, 704, 300), 640, 480, 704)
        assertEquals(link, text)
        assertNotNull(GuestLink.parse(text!!))
    }

    @Test
    fun aPictureWithoutACodeHasNoText() {
        assertNull(QrDecoder().decode(ByteArray(640 * 480) { 0x70 }, 640, 480, 640))
    }

    @Test
    fun tooSmallABufferIsRefused() {
        assertNull(QrDecoder().decode(ByteArray(100), 640, 480, 640))
    }
}
