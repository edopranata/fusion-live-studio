package io.github.fusionlivestudio.camera.call

import org.webrtc.VideoFrame
import org.webrtc.VideoSink

/** Hands frames to the renderer of the screen while there is one (screens come and go). */
class ProxySink : VideoSink {
    @Volatile
    var target: VideoSink? = null

    override fun onFrame(frame: VideoFrame) {
        target?.onFrame(frame)
    }
}
