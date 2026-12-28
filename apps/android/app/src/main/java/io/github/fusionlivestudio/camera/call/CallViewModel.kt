package io.github.fusionlivestudio.camera.call

import android.annotation.SuppressLint
import android.app.Application
import android.content.Context
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import android.util.Log
import androidx.core.content.edit
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import io.github.fusionlivestudio.camera.guest.CertificateDecisionException
import io.github.fusionlivestudio.camera.guest.CertificateStore
import io.github.fusionlivestudio.camera.guest.GuestApi
import io.github.fusionlivestudio.camera.guest.GuestLink
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** Where the call is. */
sealed interface Stage {
    data object Join : Stage

    /** The host's certificate needs the user's decision before anything is sent. */
    data class TrustHost(val link: GuestLink, val fingerprint: String, val changed: Boolean) : Stage
    data object Connecting : Stage
    data object Live : Stage
}

data class CallState(
    val stage: Stage = Stage.Join,
    val link: String = "",
    val name: String = "",
    /** A message for the user; [problem] marks it as an error. */
    val message: String = "",
    val problem: Boolean = false,
    val onAir: Boolean = false,
    val microphoneMuted: Boolean = false,
    val showMuted: Boolean = false,
    val programShown: Boolean = false,
    /** Counts the calls: a new number means a new [CallSession] for the renderers. */
    val callNumber: Int = 0,
    val frontCamera: Boolean = false,
    val canSwitchCamera: Boolean = false,
)

class CallViewModel(application: Application) : AndroidViewModel(application) {

    private val preferences = application.getSharedPreferences("fusion_live_camera", Context.MODE_PRIVATE)
    private val certificates = object : CertificateStore {
        override fun fingerprint(endpoint: String): String? = preferences.getString("certificate:$endpoint", null)
        override fun remember(endpoint: String, fingerprint: String) {
            preferences.edit { putString("certificate:$endpoint", fingerprint) }
        }
    }

    private val _state = MutableStateFlow(
        CallState(link = preferences.getString("link", "") ?: "", name = preferences.getString("name", "") ?: ""),
    )
    val state: StateFlow<CallState> = _state.asStateFlow()

    /** The call while it runs; its renderers are attached by the call screen. */
    var session: CallSession? = null
        private set
    private var api: GuestApi? = null
    private var guestSession = ""
    private var call: Job? = null

    /** The camera's and the host's pictures, for the renderers of the call screen. */
    val camera = ProxySink()
    val program = ProxySink()

    fun setLink(text: String) = _state.update { it.copy(link = text, message = "", problem = false) }
    fun setName(text: String) = _state.update { it.copy(name = text) }

    /** A link shared from another app (a chat message): taken when it holds a guest link. */
    fun linkShared(text: String) {
        val link = GuestLink.parse(text) ?: return
        if (_state.value.stage == Stage.Join) setLink(link.base)
    }

    /** Join pressed (permissions given): checks the host first, then opens the camera. */
    fun join() {
        val link = GuestLink.parse(_state.value.link)
        if (link == null) {
            fail("This is not a guest link. It looks like https://<computer>:7443/guest/… and comes from the host's Remote Guest input.")
            return
        }
        preferences.edit {
            putString("link", link.base)
            putString("name", _state.value.name.trim())
        }
        call?.cancel()
        call = viewModelScope.launch { connect(link) }
    }

    /** The user trusts the host's certificate shown in [Stage.TrustHost]. */
    fun trustHost() {
        val stage = _state.value.stage as? Stage.TrustHost ?: return
        certificates.remember(stage.link.endpoint, stage.fingerprint)
        call = viewModelScope.launch { connect(stage.link) }
    }

    fun permissionsRefused() =
        fail("The camera and microphone are needed to join. Allow them in the phone's settings for Fusion Live Camera.")

    fun cameraRefusedForScan() =
        fail("The camera is needed to scan the QR code. Paste the link instead, or allow the camera in the phone's settings for Fusion Live Camera.")

    fun cancelTrust() = _state.update { it.copy(stage = Stage.Join, message = "", problem = false) }

    private suspend fun connect(link: GuestLink) {
        _state.update { it.copy(stage = Stage.Connecting, message = "Connecting to the host…", problem = false) }
        val guest = GuestApi(link, certificates)
        try {
            withContext(Dispatchers.IO) { guest.check() }
        } catch (e: CertificateDecisionException) {
            _state.update { it.copy(stage = Stage.TrustHost(link, e.fingerprint, e.changed), message = "") }
            return
        } catch (e: Exception) {
            fail(e.message ?: "The host could not be reached.")
            return
        }
        api = guest
        val call = CallSession(getApplication(), callListener)
        session = call
        try {
            call.start(camera)
            call.setProgramSink(program)
            _state.update {
                it.copy(
                    frontCamera = call.usesFrontCamera,
                    canSwitchCamera = call.canSwitchCamera,
                    callNumber = it.callNumber + 1,
                    // Every call starts with the microphone and the show's sound on: a mute
                    // left over from the last call sent the host no sound (seen 2026-12-27).
                    microphoneMuted = false,
                    showMuted = false,
                )
            }
            useSpeaker(true)
            val offer = call.createOffer()
            val answer = withContext(Dispatchers.IO) { guest.offer(offer, _state.value.name) }
            guestSession = answer.session
            call.acceptAnswer(answer)
            call.setMicrophoneMuted(_state.value.microphoneMuted)
            call.setShowMuted(_state.value.showMuted)
            Log.i(
                TAG,
                "Call ${_state.value.callNumber}: answer from ${link.forLog()}, picture ${answer.videoHeight} lines, " +
                    "at most ${answer.videoMaxBitrate / 1000} kbit/s",
            )
        } catch (e: Exception) {
            end(e.message ?: "The call could not be started.", problem = true)
            return
        }
        pollStatus(guest)
    }

    private suspend fun pollStatus(guest: GuestApi) {
        var misses = 0
        var tick = 0
        while (currentCoroutineContextActive()) {
            delay(1000)
            if (++tick % 5 == 0) session?.logStatistics()
            val status = try {
                withContext(Dispatchers.IO) { guest.status(guestSession) }.also { misses = 0 }
            } catch (e: Exception) {
                // The host may be busy for a moment; after 10 s without an answer it is gone.
                if (++misses >= 10) {
                    end("The host does not answer any more. Join again when it is back.", problem = true)
                    return
                }
                continue
            }
            if (!status.live) {
                end(
                    if (status.replaced) "This link was opened on another device, so the call moved there."
                    else "The host ended the call.",
                    problem = false,
                )
                return
            }
            if (status.onAir != _state.value.onAir) Log.i(TAG, if (status.onAir) "On air" else "Off air")
            _state.update { it.copy(onAir = status.onAir) }
        }
    }

    private suspend fun currentCoroutineContextActive(): Boolean =
        kotlin.coroutines.coroutineContext.isActive

    private val callListener = object : CallSession.Listener {
        override fun onConnected(connected: Boolean) {
            viewModelScope.launch {
                if (connected) {
                    _state.update {
                        it.copy(stage = Stage.Live, message = "You are connected. The host can see and hear you now.", problem = false)
                    }
                } else {
                    end("The connection to the host failed. Check that this phone is on the same network as the host, then join again.", problem = true)
                }
            }
        }

        override fun onProgramArrived() {
            viewModelScope.launch { _state.update { it.copy(programShown = true) } }
        }
    }

    fun setMicrophoneMuted(muted: Boolean) {
        if (muted != _state.value.microphoneMuted) Log.i(TAG, if (muted) "Microphone muted" else "Microphone on")
        session?.setMicrophoneMuted(muted)
        _state.update { it.copy(microphoneMuted = muted) }
    }

    fun setShowMuted(muted: Boolean) {
        if (muted != _state.value.showMuted) Log.i(TAG, if (muted) "Show sound muted" else "Show sound on")
        session?.setShowMuted(muted)
        _state.update { it.copy(showMuted = muted) }
    }

    fun switchCamera() {
        session?.switchCamera { front ->
            Log.i(TAG, "Camera switched to the ${if (front) "front" else "back"} one")
            viewModelScope.launch { _state.update { it.copy(frontCamera = front) } }
        }
    }

    /** Leave pressed. */
    fun leave() = end("You left the call.", problem = false)

    private fun end(message: String, problem: Boolean) {
        if (session != null) Log.i(TAG, "Call ends: $message")
        val guest = api
        val left = guestSession
        guestSession = ""
        api = null
        val running = call
        call = null
        if (guest != null && left.isNotEmpty()) {
            viewModelScope.launch(NonCancellable + Dispatchers.IO) {
                try {
                    guest.leave(left)
                } catch (_: Exception) {
                    // the host may be gone already
                }
            }
        }
        running?.cancel()
        camera.target = null
        program.target = null
        session?.close()
        session = null
        useSpeaker(false)
        _state.update {
            it.copy(stage = Stage.Join, message = message, problem = problem, onAir = false, programShown = false)
        }
    }

    private fun fail(message: String) =
        _state.update { it.copy(stage = Stage.Join, message = message, problem = true) }

    /** The show's sound on the loudspeaker unless headphones are on; normal sound after the call. */
    private fun useSpeaker(on: Boolean) {
        val audio = getApplication<Application>().getSystemService(AudioManager::class.java) ?: return
        if (!on) {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) audio.clearCommunicationDevice()
            audio.mode = AudioManager.MODE_NORMAL
            return
        }
        audio.mode = AudioManager.MODE_IN_COMMUNICATION
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            val devices = audio.availableCommunicationDevices
            val headphones = devices.firstOrNull { it.type in HEADPHONES }
            val target = headphones ?: devices.firstOrNull { it.type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER }
            target?.let { audio.setCommunicationDevice(it) }
        } else {
            @Suppress("DEPRECATION")
            audio.isSpeakerphoneOn = !audio.isWiredHeadsetOn
        }
    }

    override fun onCleared() {
        if (session != null) end("", problem = false)
    }

    private companion object {
        const val TAG = "FusionCall"
        // Constants are copied into the app; they are only compared on Android 12 and later.
        @SuppressLint("InlinedApi")
        val HEADPHONES = setOf(
            AudioDeviceInfo.TYPE_WIRED_HEADSET,
            AudioDeviceInfo.TYPE_WIRED_HEADPHONES,
            AudioDeviceInfo.TYPE_USB_HEADSET,
            AudioDeviceInfo.TYPE_BLUETOOTH_SCO,
            AudioDeviceInfo.TYPE_BLE_HEADSET,
        )
    }
}
