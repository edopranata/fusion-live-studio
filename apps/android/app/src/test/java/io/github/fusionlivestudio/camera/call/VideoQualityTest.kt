package io.github.fusionlivestudio.camera.call

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class VideoQualityTest {
    @Test
    fun startsAtThreeFifthsOfTheHostsMaximum() {
        assertEquals(2_700_000, VideoQuality.startBitrate(4_500_000)) // 1080p
        assertEquals(1_500_000, VideoQuality.startBitrate(2_500_000)) // 720p
        assertEquals(720_000, VideoQuality.startBitrate(1_200_000)) // 480p
    }

    @Test
    fun leavesWebRtcsOwnStartWhenTheHostGivesNoMaximumOrALowOne() {
        assertNull(VideoQuality.startBitrate(0))
        assertNull(VideoQuality.startBitrate(-1))
        assertNull(VideoQuality.startBitrate(400_000))
    }
}
