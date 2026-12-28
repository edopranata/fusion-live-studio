package io.github.fusionlivestudio.camera.guest

import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody
import org.json.JSONObject
import java.io.IOException
import java.security.SecureRandom
import java.util.concurrent.TimeUnit
import javax.net.ssl.SSLContext
import javax.net.ssl.SSLHandshakeException

/** The host's answer to the guest's offer. */
data class GuestAnswer(
    val sdp: String,
    val session: String,
    /** Height of the guest's picture the host asks for (480, 720 or 1080); 0 when not given. */
    val videoHeight: Int,
    /** Highest bit rate of the guest's picture, bits per second; 0 when not given. */
    val videoMaxBitrate: Int,
)

/** What the host says about the call, asked every second. */
data class GuestStatus(val live: Boolean, val onAir: Boolean, val replaced: Boolean)

/** A request to the host failed; [message] is for the user. */
open class GuestApiException(message: String, cause: Throwable? = null) : IOException(message, cause)

/** The host's certificate needs the user's decision first (see [PinnedTrustManager]). */
class CertificateDecisionException(val fingerprint: String, val changed: Boolean) :
    GuestApiException(
        if (changed) "The certificate of this computer has changed." else "This computer is not known yet.",
    )

/**
 * The guest requests of Fusion Live Studio's guest server, the same as its guest page makes:
 * `POST <link>/offer` (non-trickle SDP), `GET <link>/status?session=…`, `POST <link>/leave`.
 * Blocking calls: run them off the main thread.
 */
class GuestApi(private val link: GuestLink, store: CertificateStore) {

    private val client: OkHttpClient = run {
        val trust = PinnedTrustManager(store, link.endpoint)
        val tls = SSLContext.getInstance("TLS").apply { init(null, arrayOf(trust), SecureRandom()) }
        OkHttpClient.Builder()
            .sslSocketFactory(tls.socketFactory, trust)
            // The certificate is pinned for this host and port; its name does not matter.
            .hostnameVerifier { _, _ -> true }
            .connectTimeout(5, TimeUnit.SECONDS)
            .readTimeout(15, TimeUnit.SECONDS) // the host builds its pipeline before it answers
            .build()
    }

    /** Checks that the host can be reached and its certificate is trusted. */
    fun check() {
        status("")
    }

    fun offer(sdp: String, name: String): GuestAnswer {
        val body = JSONObject().put("sdp", sdp).put("name", name.trim().take(60)).toString()
        return parseAnswer(post("offer", body))
    }

    fun status(session: String): GuestStatus {
        val request = Request.Builder().url("${link.base}/status?session=" + java.net.URLEncoder.encode(session, "UTF-8"))
            .header("Cache-Control", "no-store").build()
        return parseStatus(send(request))
    }

    fun leave(session: String) {
        post("leave", JSONObject().put("session", session).toString())
    }

    private fun post(action: String, json: String): String {
        val request = Request.Builder().url("${link.base}/$action")
            .post(json.toRequestBody("application/json".toMediaType())).build()
        return send(request)
    }

    private fun send(request: Request): String {
        try {
            client.newCall(request).execute().use { response ->
                val text = response.body.string()
                if (!response.isSuccessful) {
                    throw GuestApiException(errorOf(text) ?: when (response.code) {
                        404 -> "This guest link is not active. Ask the host for a new link, or try again when the show has started."
                        else -> "The host could not take the call (${response.code})."
                    })
                }
                return text
            }
        } catch (e: SSLHandshakeException) {
            throw certificateProblem(e) ?: GuestApiException("A secure connection to the host could not be made.", e)
        } catch (e: GuestApiException) {
            throw e
        } catch (e: IOException) {
            throw certificateProblem(e) ?: GuestApiException(
                "The host could not be reached. Check that this phone is on the same network as the host.", e,
            )
        }
    }

    companion object {
        fun parseAnswer(text: String): GuestAnswer {
            val json = JSONObject(text)
            val sdp = json.optString("sdp")
            if (!sdp.startsWith("v=0")) throw GuestApiException(errorOf(text) ?: "The host sent no answer.")
            val video = json.optJSONObject("video")
            return GuestAnswer(
                sdp = sdp,
                session = json.optString("session"),
                videoHeight = video?.optInt("height") ?: 0,
                videoMaxBitrate = video?.optInt("maxBitrate") ?: 0,
            )
        }

        fun parseStatus(text: String): GuestStatus {
            val json = JSONObject(text)
            return GuestStatus(
                live = json.optBoolean("live"),
                onAir = json.optBoolean("onAir"),
                replaced = json.optBoolean("replaced"),
            )
        }

        private fun errorOf(text: String): String? =
            try {
                JSONObject(text).optString("error").ifEmpty { null }
            } catch (_: Exception) {
                null
            }

        private fun certificateProblem(e: Throwable): CertificateDecisionException? {
            var cause: Throwable? = e
            while (cause != null) {
                when (cause) {
                    is UnknownCertificateException -> return CertificateDecisionException(cause.fingerprint, changed = false)
                    is ChangedCertificateException -> return CertificateDecisionException(cause.fingerprint, changed = true)
                }
                cause = cause.cause
            }
            return null
        }
    }
}
