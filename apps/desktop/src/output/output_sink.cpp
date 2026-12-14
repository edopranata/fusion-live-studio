#include "output/output_sink.h"

namespace fusion::output {

QString sinkStateName(SinkState state)
{
    switch (state) {
    case SinkState::Stopped:
        return QStringLiteral("stopped");
    case SinkState::Starting:
        return QStringLiteral("starting");
    case SinkState::Running:
        return QStringLiteral("running");
    case SinkState::Stopping:
        return QStringLiteral("stopping");
    case SinkState::Failed:
        return QStringLiteral("failed");
    }
    return {};
}

void OutputSink::setState(SinkState state, const QString& error)
{
    if (state == SinkState::Failed) {
        m_lastError = error;
    } else if (state == SinkState::Starting) {
        m_lastError.clear();
    }
    if (state == m_state) {
        return;
    }
    m_state = state;
    emit stateChanged(state);
}

} // namespace fusion::output
