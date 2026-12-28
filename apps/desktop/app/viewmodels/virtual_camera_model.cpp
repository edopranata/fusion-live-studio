#include "viewmodels/virtual_camera_model.h"

#include "gstreamer/virtual_camera.h"

namespace fusion::ui {

VirtualCameraModel::VirtualCameraModel(media::VirtualCamera& camera, QObject* parent)
    : QObject(parent), m_camera(camera)
{
    connect(&m_camera, &media::VirtualCamera::stateChanged, this, &VirtualCameraModel::stateChanged);
    connect(&m_camera, &media::VirtualCamera::inUseChanged, this, &VirtualCameraModel::inUseChanged);
    connect(&m_camera, &media::VirtualCamera::errorOccurred, this, &VirtualCameraModel::errorOccurred);
}

QString VirtualCameraModel::state() const
{
    return media::virtualCameraStateName(m_camera.state());
}

bool VirtualCameraModel::active() const
{
    return m_camera.isActive();
}

QString VirtualCameraModel::error() const
{
    return m_camera.error();
}

bool VirtualCameraModel::inUse() const
{
    return m_camera.inUse();
}

bool VirtualCameraModel::supportedSystem() const
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

QString VirtualCameraModel::cameraName() const
{
    return QStringLiteral("Fusion Live Studio");
}

void VirtualCameraModel::toggle()
{
    if (m_camera.isActive()) {
        m_camera.stop();
    } else {
        m_camera.start();
    }
}

} // namespace fusion::ui
