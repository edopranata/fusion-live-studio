package org.webrtc;

import android.media.MediaCodecInfo;
import android.media.MediaCodecList;
import android.util.Log;

import androidx.annotation.Nullable;

import java.util.ArrayList;
import java.util.List;

/**
 * The video encoders of a call: this phone's hardware H.264 encoder if it has one, and WebRTC's
 * default factory for everything else.
 *
 * WebRTC's own hardware factory takes H.264 only from encoders named "OMX.qcom." or
 * "OMX.Exynos.", so it never takes today's Codec2 encoders ("c2.mtk.avc.encoder" on
 * MediaTek). A phone without a hardware VP8 encoder then encoded VP8 in software: it lowered
 * its picture to 270x480 within 10 s at 1080p and took more than a minute to get back to
 * 540x960 (2026-12-28). The encoder is made as WebRTC's factory makes it.
 *
 * In package org.webrtc because HardwareVideoEncoder and its helpers are package-private.
 */
public final class GuestVideoEncoderFactory implements VideoEncoderFactory {
    private static final String TAG = "GuestVideoEncoders";

    /** As WebRTC's factory: key frames when the host asks for one. */
    private static final int KEY_FRAME_INTERVAL_SEC = 3600;

    private final VideoEncoderFactory fallback;
    @Nullable private final EglBase14.Context sharedContext;
    @Nullable private final MediaCodecInfo h264;

    public GuestVideoEncoderFactory(@Nullable EglBase.Context sharedContext) {
        fallback = new DefaultVideoEncoderFactory(sharedContext, true, true);
        this.sharedContext = sharedContext instanceof EglBase14.Context ? (EglBase14.Context) sharedContext : null;
        h264 = findHardwareH264();
        Log.i(TAG, h264 != null ? "Hardware H.264 encoder: " + h264.getName() : "No hardware H.264 encoder");
    }

    /** Whether this phone encodes H.264 in hardware: then the call offers H.264 first. */
    public boolean hasHardwareH264() {
        return h264 != null;
    }

    @Nullable
    @Override
    public VideoEncoder createEncoder(VideoCodecInfo info) {
        if (h264 != null && "H264".equalsIgnoreCase(info.name)
                && H264Utils.isSameH264Profile(info.params,
                        MediaCodecUtils.getCodecProperties(VideoCodecMimeType.H264, false))) {
            MediaCodecInfo.CodecCapabilities capabilities =
                    h264.getCapabilitiesForType(VideoCodecMimeType.H264.mimeType());
            Integer surfaceFormat = MediaCodecUtils.selectColorFormat(MediaCodecUtils.TEXTURE_COLOR_FORMATS, capabilities);
            Integer bufferFormat = MediaCodecUtils.selectColorFormat(MediaCodecUtils.ENCODER_COLOR_FORMATS, capabilities);
            return new HardwareVideoEncoder(new MediaCodecWrapperFactoryImpl(), h264.getName(),
                    VideoCodecMimeType.H264, surfaceFormat, bufferFormat, info.params, KEY_FRAME_INTERVAL_SEC,
                    0, new BaseBitrateAdjuster(), sharedContext);
        }
        return fallback.createEncoder(info);
    }

    @Override
    public VideoCodecInfo[] getSupportedCodecs() {
        List<VideoCodecInfo> codecs = new ArrayList<>();
        if (h264 != null) {
            // Constrained baseline (42e01f), packetization-mode=1: what the host decodes.
            codecs.add(H264Utils.DEFAULT_H264_BASELINE_PROFILE_CODEC);
        }
        for (VideoCodecInfo codec : fallback.getSupportedCodecs()) {
            if (h264 == null || !"H264".equalsIgnoreCase(codec.name)) {
                codecs.add(codec);
            }
        }
        return codecs.toArray(new VideoCodecInfo[0]);
    }

    @Nullable
    private static MediaCodecInfo findHardwareH264() {
        MediaCodecInfo[] infos;
        try {
            infos = new MediaCodecList(MediaCodecList.REGULAR_CODECS).getCodecInfos();
        } catch (RuntimeException e) {
            Log.w(TAG, "Encoders not listed: " + e.getMessage());
            return null;
        }
        String mime = VideoCodecMimeType.H264.mimeType();
        for (MediaCodecInfo info : infos) {
            if (!info.isEncoder() || !MediaCodecUtils.codecSupportsType(info, VideoCodecMimeType.H264)) {
                continue;
            }
            if (!MediaCodecUtils.isHardwareAccelerated(info) || MediaCodecUtils.isSoftwareOnly(info)) {
                continue;
            }
            try {
                if (MediaCodecUtils.selectColorFormat(MediaCodecUtils.ENCODER_COLOR_FORMATS,
                        info.getCapabilitiesForType(mime)) != null) {
                    return info;
                }
            } catch (IllegalArgumentException e) {
                Log.w(TAG, "No capabilities of " + info.getName() + ": " + e.getMessage());
            }
        }
        return null;
    }
}
