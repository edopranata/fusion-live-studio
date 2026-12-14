#include "gstreamer/device_in_use.h"

namespace fusion::media {

bool cameraInUseElsewhere(const QString& /*deviceId*/)
{
    return false; // not known on this platform
}

int cameraIndex(const QString& /*deviceId*/)
{
    return -1;
}

} // namespace fusion::media
