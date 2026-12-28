package io.github.fusionlivestudio.camera.call

import android.content.Context
import android.util.Log
import io.github.fusionlivestudio.camera.guest.GuestAnswer
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.TimeoutCancellationException
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withTimeout
import org.webrtc.AudioTrack
import org.webrtc.Camera2Enumerator
import org.webrtc.CameraVideoCapturer
import org.webrtc.DataChannel
import org.webrtc.DefaultVideoDecoderFactory
import org.webrtc.DefaultVideoEncoderFactory
import org.webrtc.EglBase
import org.webrtc.IceCandidate
import org.webrtc.MediaConstraints
import org.webrtc.MediaStream
import org.webrtc.MediaStreamTrack
import org.webrtc.PeerConnection
import org.webrtc.PeerConnectionFactory
import org.webrtc.RtpParameters
import org.webrtc.RtpReceiver
import org.webrtc.RtpSender
import org.webrtc.RtpTransceiver
import org.webrtc.SdpObserver
import org.webrtc.SessionDescription
import org.webrtc.SurfaceTextureHelper
import org.webrtc.VideoSink
import org.webrtc.VideoSource
import org.webrtc.VideoTrack
import org.webrtc.audio.JavaAudioDeviceModule
import kotlin.coroutines.resume
import kotlin.coroutines.resumeWithException

/**
 * One call to the host: this phone's camera and microphone go to the host, and the host sends
 * the show back (Program, and its sound without this guest's own: mix-minus). Built like the
 * desktop's guest page: one bundle, sendrecv transceivers with VP8 and Opus first, the offer
 * sent once the network addresses are gathered (the host does not take trickled candidates).
 *
 * Create it, call [start] (camera), [createOffer], then [acceptAnswer] with the host's answer;
 * [close] ends everything. Not thread safe: use it from one coroutine scope.
 */
class CallSession(
    private val context: Context,
    private val listener: Listener,
) {
    interface Listener {
        /** The connection to the host is up (true) or was lost for good (false). */
        fun onConnected(connected: Boolean)

        /** The host's picture (Program) has arrived. */
        fun onProgramArrived()
    }

    val eglBase: EglBase = EglBase.create()

    private val factory: PeerConnectionFactory
    private var capturer: CameraVideoCapturer? = null
    private var textureHelper: SurfaceTextureHelper? = null
    private var videoSource: VideoSource? = null
    private var localVideo: VideoTrack? = null
    private var localAudio: AudioTrack? = null
    private var remoteAudio: AudioTrack? = null
    private var remoteVideo: VideoTrack? = null
    private var videoSender: RtpSender? = null
    private var peer: PeerConnection? = null
    private val gathered = CompletableDeferred<Unit>()
    private var programSink: VideoSink? = null
    private var showMuted = false
    private val enumerator = Camera2Enumerator(context)
    private var cameraName: String? = null

    /** Size and rate the camera is opened with; the host may ask for another height. */
    var captureHeight = 720
        private set

    init {
        initializeOnce(context)
        val audio = JavaAudioDeviceModule.builder(context)
            .setUseHardwareAcousticEchoCanceler(true) // the show's sound plays on this phone
            .setUseHardwareNoiseSuppressor(true)
            .createAudioDeviceModule()
        factory = PeerConnectionFactory.builder()
            .setAudioDeviceModule(audio)
            .setVideoEncoderFactory(DefaultVideoEncoderFactory(eglBase.eglBaseContext, true, true))
            .setVideoDecoderFactory(DefaultVideoDecoderFactory(eglBase.eglBaseContext))
            .createPeerConnectionFactory()
        audio.release() // the factory holds its own reference
    }

    /** Whether this phone has a front and a back camera to switch between. */
    val canSwitchCamera: Boolean
        get() = enumerator.deviceNames.any { enumerator.isFrontFacing(it) } &&
            enumerator.deviceNames.any { enumerator.isBackFacing(it) }

    val usesFrontCamera: Boolean
        get() = cameraName?.let { enumerator.isFrontFacing(it) } ?: false

    /** Opens the camera (the back one first: the phone films the show) and the microphone. */
    fun start(localSink: VideoSink) {
        val names = enumerator.deviceNames
        val name = names.firstOrNull { enumerator.isBackFacing(it) } ?: names.firstOrNull()
            ?: throw IllegalStateException("This phone has no camera that can be opened.")
        cameraName = name
        val source = factory.createVideoSource(false)
        val helper = SurfaceTextureHelper.create("camera", eglBase.eglBaseContext)
        val camera = enumerator.createCapturer(name, null)
        camera.initialize(helper, context, source.capturerObserver)
        camera.startCapture(widthFor(captureHeight), captureHeight, FRAME_RATE)
        videoSource = source
        textureHelper = helper
        capturer = camera
        localVideo = factory.createVideoTrack("camera", source).also { it.addSink(localSink) }
        localAudio = factory.createAudioTrack("microphone", factory.createAudioSource(MediaConstraints()))
    }

    /** Builds the offer and waits until its network addresses are in it (at most 3 s). */
    suspend fun createOffer(): String {
        val config = PeerConnection.RTCConfiguration(emptyList()).apply {
            bundlePolicy = PeerConnection.BundlePolicy.MAXBUNDLE
            rtcpMuxPolicy = PeerConnection.RtcpMuxPolicy.REQUIRE
            sdpSemantics = PeerConnection.SdpSemantics.UNIFIED_PLAN
            continualGatheringPolicy = PeerConnection.ContinualGatheringPolicy.GATHER_ONCE
        }
        val connection = factory.createPeerConnection(config, observer)
            ?: throw IllegalStateException("The call could not be set up on this phone.")
        peer = connection
        val init = { RtpTransceiver.RtpTransceiverInit(RtpTransceiver.RtpTransceiverDirection.SEND_RECV, listOf(STREAM)) }
        val video = connection.addTransceiver(localVideo, init())
        prefer(video, MediaStreamTrack.MediaType.MEDIA_TYPE_VIDEO, "VP8")
        videoSender = video.sender
        val audio = connection.addTransceiver(localAudio, init())
        prefer(audio, MediaStreamTrack.MediaType.MEDIA_TYPE_AUDIO, "opus")

        val offer = sdp { connection.createOffer(it, MediaConstraints()) }
        unit { connection.setLocalDescription(it, offer) }
        try {
            withTimeout(GATHER_TIMEOUT_MS) { gathered.await() }
        } catch (_: TimeoutCancellationException) {
            // enough for the addresses of this network, as the guest page does
        }
        return Sdp.withoutVideoOrientation(connection.localDescription?.description ?: offer.description)
    }

    /** Takes the host's answer and the picture size and bit rate it asks for. */
    suspend fun acceptAnswer(answer: GuestAnswer) {
        val connection = peer ?: return
        unit { connection.setRemoteDescription(it, SessionDescription(SessionDescription.Type.ANSWER, answer.sdp)) }
        applyQuality(answer.videoHeight, answer.videoMaxBitrate)
    }

    private fun applyQuality(height: Int, maxBitrate: Int) {
        if (height > 0 && height != captureHeight) {
            captureHeight = height
            capturer?.changeCaptureFormat(widthFor(height), height, FRAME_RATE)
        }
        val sender = videoSender ?: return
        val parameters = sender.parameters
        if (maxBitrate > 0) {
            parameters.encodings.firstOrNull()?.maxBitrateBps = maxBitrate
        }
        // The picture keeps the size the host asked for; when bandwidth or the phone's
        // processor runs short, fewer pictures per second are sent instead. By default WebRTC
        // began smaller and raised the size slowly: a phone at 1080p sent 540x960 for 46 s
        // although its full bit rate was there (2026-12-28).
        parameters.degradationPreference = RtpParameters.DegradationPreference.MAINTAIN_RESOLUTION
        if (!sender.setParameters(parameters)) {
            Log.w(TAG, "Picture size and bit rate not set on the sender")
        }
        // The estimate starts near the chosen quality, so the picture is not sent small for
        // the first minute (see VideoQuality).
        VideoQuality.startBitrate(maxBitrate)?.let { start ->
            if (peer?.setBitrate(null, start, maxBitrate) != true) {
                Log.w(TAG, "Start bit rate not set")
            }
        }
    }

    /**
     * One log line about what the call sends and receives (for checks with a phone): frames
     * encoded and sent, picture size, encoder, keyframes the host asked for, and the frames of
     * the host's picture decoded here.
     */
    fun logStatistics() {
        val connection = peer ?: return
        connection.getStats { report ->
            val parts = mutableListOf<String>()
            for (stats in report.statsMap.values) {
                val m = stats.members
                val kind = m["kind"] as? String ?: continue
                when (stats.type) {
                    "outbound-rtp" -> if (kind == "video") {
                        parts += "sent video: ${m["framesEncoded"]} encoded, ${m["framesSent"]} sent, " +
                            "${m["frameWidth"]}x${m["frameHeight"]} at ${m["framesPerSecond"] ?: 0} fps, " +
                            "${kib(m["bytesSent"])} KiB, encoder ${m["encoderImplementation"]}, " +
                            "keyframes ${m["keyFramesEncoded"]}, PLI ${m["pliCount"]}, NACK ${m["nackCount"]}, " +
                            "limited by ${m["qualityLimitationReason"]}, active ${m["active"]}"
                    } else {
                        parts += "sent sound: ${m["packetsSent"]} packets, ${kib(m["bytesSent"])} KiB"
                    }
                    "inbound-rtp" -> if (kind == "video") {
                        parts += "Program: ${m["framesDecoded"]} decoded, ${m["frameWidth"]}x${m["frameHeight"]}, " +
                            "${kib(m["bytesReceived"])} KiB, lost ${m["packetsLost"]}"
                    } else {
                        parts += "show sound: ${m["packetsReceived"]} packets, lost ${m["packetsLost"]}"
                    }
                }
            }
            Log.i(TAG, "Statistics: " + parts.sorted().joinToString("; "))
        }
    }

    private fun kib(bytes: Any?): Long = ((bytes as? Number)?.toLong() ?: 0L) / 1024

    fun setProgramSink(sink: VideoSink?) {
        programSink?.let { remoteVideo?.removeSink(it) }
        programSink = sink
        sink?.let { remoteVideo?.addSink(it) }
    }

    fun setMicrophoneMuted(muted: Boolean) {
        localAudio?.setEnabled(!muted)
    }

    fun setShowMuted(muted: Boolean) {
        showMuted = muted
        remoteAudio?.setEnabled(!muted)
    }

    /** Front to back camera and back again; [done] gets whether the front one is now in use. */
    fun switchCamera(done: (Boolean) -> Unit) {
        capturer?.switchCamera(object : CameraVideoCapturer.CameraSwitchHandler {
            override fun onCameraSwitchDone(isFrontCamera: Boolean) {
                cameraName = enumerator.deviceNames.firstOrNull {
                    if (isFrontCamera) enumerator.isFrontFacing(it) else enumerator.isBackFacing(it)
                }
                done(isFrontCamera)
            }

            override fun onCameraSwitchError(error: String?) {
                Log.w(TAG, "Camera switch failed: $error")
            }
        })
    }

    fun close() {
        try {
            capturer?.stopCapture()
        } catch (_: InterruptedException) {
            Thread.currentThread().interrupt()
        }
        peer?.dispose() // also disposes the transceivers and remote tracks
        peer = null
        capturer?.dispose()
        capturer = null
        localVideo?.dispose()
        localVideo = null
        localAudio?.dispose()
        localAudio = null
        videoSource?.dispose()
        videoSource = null
        textureHelper?.dispose()
        textureHelper = null
        factory.dispose()
        eglBase.release()
    }

    private val observer = object : PeerConnection.Observer {
        override fun onIceGatheringChange(state: PeerConnection.IceGatheringState?) {
            if (state == PeerConnection.IceGatheringState.COMPLETE) gathered.complete(Unit)
        }

        override fun onConnectionChange(state: PeerConnection.PeerConnectionState?) {
            Log.i(TAG, "Connection: $state")
            when (state) {
                PeerConnection.PeerConnectionState.CONNECTED -> listener.onConnected(true)
                PeerConnection.PeerConnectionState.FAILED -> listener.onConnected(false)
                else -> Unit
            }
        }

        override fun onTrack(transceiver: RtpTransceiver?) {
            when (val track = transceiver?.receiver?.track()) {
                is VideoTrack -> {
                    remoteVideo = track
                    programSink?.let { track.addSink(it) }
                    listener.onProgramArrived()
                }
                is AudioTrack -> {
                    remoteAudio = track
                    track.setEnabled(!showMuted)
                }
            }
        }

        override fun onSignalingChange(state: PeerConnection.SignalingState?) = Unit
        override fun onIceConnectionChange(state: PeerConnection.IceConnectionState?) = Unit
        override fun onIceConnectionReceivingChange(receiving: Boolean) = Unit
        override fun onIceCandidate(candidate: IceCandidate?) = Unit
        override fun onIceCandidatesRemoved(candidates: Array<out IceCandidate>?) = Unit
        override fun onAddStream(stream: MediaStream?) = Unit
        override fun onRemoveStream(stream: MediaStream?) = Unit
        override fun onDataChannel(channel: DataChannel?) = Unit
        override fun onRenegotiationNeeded() = Unit
        override fun onAddTrack(receiver: RtpReceiver?, streams: Array<out MediaStream>?) = Unit
    }

    /** The host decodes VP8 and Opus everywhere: put them first, keep the rest after them. */
    private fun prefer(transceiver: RtpTransceiver, type: MediaStreamTrack.MediaType, name: String) {
        val codecs = factory.getRtpSenderCapabilities(type).codecs
        val (first, rest) = codecs.partition { it.name.equals(name, ignoreCase = true) }
        if (first.isEmpty()) return
        try {
            transceiver.setCodecPreferences(first + rest)
        } catch (e: Exception) {
            Log.w(TAG, "Codec order not set: ${e.message}")
        }
    }

    private suspend fun sdp(call: (SdpObserver) -> Unit): SessionDescription =
        suspendCancellableCoroutine { continuation ->
            call(object : SdpObserver {
                override fun onCreateSuccess(description: SessionDescription) = continuation.resume(description)
                override fun onCreateFailure(error: String?) =
                    continuation.resumeWithException(IllegalStateException("The offer could not be made: $error"))
                override fun onSetSuccess() = Unit
                override fun onSetFailure(error: String?) = Unit
            })
        }

    private suspend fun unit(call: (SdpObserver) -> Unit): Unit =
        suspendCancellableCoroutine { continuation ->
            call(object : SdpObserver {
                override fun onCreateSuccess(description: SessionDescription?) = Unit
                override fun onCreateFailure(error: String?) = Unit
                override fun onSetSuccess() = continuation.resume(Unit)
                override fun onSetFailure(error: String?) =
                    continuation.resumeWithException(IllegalStateException("The host's answer could not be used: $error"))
            })
        }

    companion object {
        private const val TAG = "FusionCall"
        private const val STREAM = "guest"
        const val FRAME_RATE = 30
        private const val GATHER_TIMEOUT_MS = 3000L

        fun widthFor(height: Int): Int = (height * 16 + 8) / 9 / 2 * 2

        private var initialized = false

        @Synchronized
        private fun initializeOnce(context: Context) {
            if (initialized) return
            PeerConnectionFactory.initialize(
                PeerConnectionFactory.InitializationOptions.builder(context.applicationContext)
                    .createInitializationOptions(),
            )
            initialized = true
        }
    }
}
