// How many 1080p60 H.264 hardware encoders (VideoToolbox) keep up at once.
// Usage: encoders <count> <videotestsrc pattern> <seconds> [kbps]
// Prints the frames per second each encoder delivered. Part of scripts/endurance.
#include <gst/gst.h>
#include <stdio.h>
#include <stdlib.h>

#define kMaxEncoders 16

static guint64 counts[kMaxEncoders];

static GstPadProbeReturn countFrame(GstPad* pad, GstPadProbeInfo* info, gpointer index)
{
    (void)pad;
    (void)info;
    counts[GPOINTER_TO_INT(index)]++;
    return GST_PAD_PROBE_OK;
}

int main(int argc, char** argv)
{
    gst_init(&argc, &argv);
    if (argc < 4) {
        g_printerr("usage: %s <count> <pattern> <seconds> [kbps]\n", argv[0]);
        return 2;
    }
    const int count = CLAMP(atoi(argv[1]), 1, kMaxEncoders);
    const char* pattern = argv[2];
    const int seconds = MAX(atoi(argv[3]), 1);
    const int kbps = argc > 4 ? atoi(argv[4]) : 6000;

    GString* description = g_string_new(NULL);
    g_string_append_printf(description,
                           "videotestsrc is-live=true pattern=%s horizontal-speed=8 ! "
                           "video/x-raw,format=NV12,width=1920,height=1080,framerate=60/1 ! tee name=t ",
                           pattern);
    for (int k = 0; k < count; ++k) {
        g_string_append_printf(description,
                               "t. ! queue leaky=downstream max-size-buffers=60 max-size-time=0 max-size-bytes=0 ! "
                               "vtenc_h264_hw realtime=true allow-frame-reordering=false bitrate=%d "
                               "max-keyframe-interval=120 ! fakesink name=s%d sync=false ",
                               kbps, k);
    }
    GError* error = NULL;
    GstElement* pipeline = gst_parse_launch(description->str, &error);
    g_string_free(description, TRUE);
    if (!pipeline) {
        g_printerr("%s\n", error ? error->message : "pipeline not created");
        return 1;
    }
    for (int k = 0; k < count; ++k) {
        char name[8];
        snprintf(name, sizeof name, "s%d", k);
        GstElement* sink = gst_bin_get_by_name(GST_BIN(pipeline), name);
        GstPad* pad = gst_element_get_static_pad(sink, "sink");
        gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, countFrame, GINT_TO_POINTER(k), NULL);
        gst_object_unref(pad);
        gst_object_unref(sink);
    }
    gst_element_set_state(pipeline, GST_STATE_PLAYING);
    g_usleep(2 * G_USEC_PER_SEC); // warm-up
    guint64 start[kMaxEncoders];
    for (int k = 0; k < count; ++k) {
        start[k] = counts[k];
    }
    g_usleep((gulong)seconds * G_USEC_PER_SEC);
    double lowest = 1e9;
    g_print("%d encoders %s:", count, pattern);
    for (int k = 0; k < count; ++k) {
        const double fps = (double)(counts[k] - start[k]) / seconds;
        lowest = MIN(lowest, fps);
        g_print(" %.1f", fps);
    }
    g_print("  -> min %.1f fps\n", lowest);
    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(pipeline);
    return 0;
}
