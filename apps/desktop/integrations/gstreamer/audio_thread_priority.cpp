#include "gstreamer/audio_thread_priority.h"

#ifdef _WIN32
#include "core/logging.h"

#include <windows.h>

#include <atomic>
#endif

#include <QtGlobal>

namespace fusion::media {

#ifdef _WIN32

namespace {

// Whether this thread runs a pipeline's task with a raised priority, and its priority before.
thread_local bool t_raised = false;
thread_local int t_previousPriority = THREAD_PRIORITY_NORMAL;
std::atomic<int> g_raised{0};
// The first success and the first failure are logged.
std::atomic<bool> g_reportedRaised{false};
std::atomic<bool> g_reportedFailure{false};

void reportOnce(bool raised, DWORD error)
{
    if ((raised ? g_reportedRaised : g_reportedFailure).exchange(true)) {
        return;
    }
    if (raised) {
        qCInfo(lcAudio) << "Sound threads run with a raised priority (the mix and sound inputs"
                        << "time critical, inputs with pictures highest)";
    } else {
        qCWarning(lcAudio) << "Windows did not raise the priority of a sound thread (error"
                           << error << "); other applications may make the sound late";
    }
}

void applyThreadPriority(GstMessage* message, int priority)
{
    GstStreamStatusType type = GST_STREAM_STATUS_TYPE_CREATE;
    GstElement* owner = nullptr;
    gst_message_parse_stream_status(message, &type, &owner);
    if (type == GST_STREAM_STATUS_TYPE_ENTER) {
        if (t_raised) {
            return;
        }
        HANDLE thread = GetCurrentThread();
        const int previous = GetThreadPriority(thread);
        const bool raised = previous != THREAD_PRIORITY_ERROR_RETURN
            && SetThreadPriority(thread, priority) != FALSE;
        if (raised) {
            t_raised = true;
            t_previousPriority = previous;
            ++g_raised;
        }
        reportOnce(raised, raised ? 0 : GetLastError());
    } else if (type == GST_STREAM_STATUS_TYPE_LEAVE && t_raised) {
        SetThreadPriority(GetCurrentThread(), t_previousPriority);
        t_raised = false;
        --g_raised;
    }
}

} // namespace

void applyAudioThreadPriority(GstMessage* message)
{
    applyThreadPriority(message, THREAD_PRIORITY_TIME_CRITICAL);
}

void applyInputThreadPriority(GstMessage* message, InputThreadPriority priority)
{
    switch (priority) {
    case InputThreadPriority::Normal:
        return;
    case InputThreadPriority::Media:
        applyThreadPriority(message, THREAD_PRIORITY_HIGHEST);
        return;
    case InputThreadPriority::Audio:
        applyThreadPriority(message, THREAD_PRIORITY_TIME_CRITICAL);
        return;
    }
}

int raisedAudioThreads()
{
    return g_raised.load();
}

#else

void applyAudioThreadPriority(GstMessage* message)
{
    Q_UNUSED(message);
}

void applyInputThreadPriority(GstMessage* message, InputThreadPriority priority)
{
    Q_UNUSED(message);
    Q_UNUSED(priority);
}

int raisedAudioThreads()
{
    return 0;
}

#endif

} // namespace fusion::media
