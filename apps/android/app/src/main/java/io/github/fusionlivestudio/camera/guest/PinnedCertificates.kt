package io.github.fusionlivestudio.camera.guest

import android.annotation.SuppressLint
import java.security.MessageDigest
import java.security.cert.CertificateException
import java.security.cert.X509Certificate
import javax.net.ssl.X509TrustManager

/** Where the trusted certificates are remembered: one fingerprint per host and port. */
interface CertificateStore {
    fun fingerprint(endpoint: String): String?
    fun remember(endpoint: String, fingerprint: String)
}

/** The host's certificate has not been seen before: the user decides whether to trust it. */
class UnknownCertificateException(val fingerprint: String) :
    CertificateException("The certificate of this computer is not known yet")

/** The host's certificate is not the one that was trusted before. */
class ChangedCertificateException(val fingerprint: String) :
    CertificateException("The certificate of this computer has changed")

/**
 * Fusion Live Studio makes its own certificate for guests (self-signed, kept for a year), so
 * no certificate authority can vouch for it. The app trusts a host's certificate once the user
 * has accepted it (trust on first use, as a browser's warning page does, but remembered), and
 * from then on only that certificate for that host and port. It never trusts a certificate the
 * user has not accepted: an unknown or changed one ends the handshake.
 */
@SuppressLint("CustomX509TrustManager") // pinning, as described above
class PinnedTrustManager(
    private val store: CertificateStore,
    private val endpoint: String,
) : X509TrustManager {

    override fun checkServerTrusted(chain: Array<out X509Certificate>?, authType: String?) {
        val leaf = chain?.firstOrNull() ?: throw CertificateException("The computer sent no certificate")
        leaf.checkValidity()
        val given = fingerprintOf(leaf.encoded)
        val known = store.fingerprint(endpoint)
        when {
            known == null -> throw UnknownCertificateException(given)
            !known.equals(given, ignoreCase = true) -> throw ChangedCertificateException(given)
        }
    }

    override fun checkClientTrusted(chain: Array<out X509Certificate>?, authType: String?) =
        throw CertificateException("Not used")

    override fun getAcceptedIssuers(): Array<X509Certificate> = emptyArray()

    companion object {
        /** SHA-256 of the certificate, as pairs of hex digits with colons (as browsers show it). */
        fun fingerprintOf(der: ByteArray): String =
            MessageDigest.getInstance("SHA-256").digest(der).joinToString(":") { "%02X".format(it) }
    }
}
