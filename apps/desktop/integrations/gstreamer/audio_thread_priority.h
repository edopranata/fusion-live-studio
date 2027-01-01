#pragma once

#include <gst/gst.h>

namespace fusion::media {

// Gives the streaming threads of a sound pipeline a higher scheduling priority, so that
// other applications keeping the computer busy (a build, a browser) do not make the sound
// late. Call from the pipeline's bus sync handler with every GST_MESSAGE_STREAM_STATUS: the
// "enter" and "leave" messages come on the thread they describe.
//  - Windows: SetThreadPriority on enter, the previous priority again on leave (GStreamer's
//    task pool runs other pipelines' tasks on the same threads later). Not MMCSS
//    (AvSetMmThreadCharacteristics): GLib gives a new thread the priority of the thread
//    that creates it and aborts the application when Windows refuses that priority, as it
//    does for an MMCSS one (2026-12-30: a clip's decoder made a thread from such a thread).
//  - Other systems: nothing.
void applyAudioThreadPriority(GstMessage* message);

// The priority for the threads of an input's pipeline.
enum class InputThreadPriority {
    Normal, // no sound: the operating system's normal scheduling
    Media,  // sound together with pictures (clips, cameras, NDI, guests): above ordinary
            // applications but below sound alone (their pictures take much CPU)
    Audio,  // sound only (sound cards): as the mixer
};

// As applyAudioThreadPriority, for the streaming threads of an input's pipeline.
void applyInputThreadPriority(GstMessage* message, InputThreadPriority priority);

// Threads currently raised by these functions (0 where they do nothing).
int raisedAudioThreads();

} // namespace fusion::media
