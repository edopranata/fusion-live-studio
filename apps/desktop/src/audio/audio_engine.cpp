#include "audio/audio_engine.h"

#include "core/logging.h"

namespace fusion::audio {

QString audioStatusName(AudioStatus status)
{
    switch (status) {
    case AudioStatus::Stopped:
        return QStringLiteral("stopped");
    case AudioStatus::Starting:
        return QStringLiteral("starting");
    case AudioStatus::Running:
        return QStringLiteral("running");
    case AudioStatus::Error:
        return QStringLiteral("error");
    }
    return QStringLiteral("stopped");
}

void AudioEngine::setStatus(AudioStatus status, const QString& message)
{
    if (status == m_status && message == m_statusMessage) {
        return;
    }
    m_status = status;
    m_statusMessage = message;
    if (status == AudioStatus::Error) {
        qCWarning(lcAudio).noquote() << "Audio engine error:" << message;
    }
    emit statusChanged();
}

} // namespace fusion::audio
