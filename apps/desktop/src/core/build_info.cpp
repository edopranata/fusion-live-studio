#include "core/build_info.h"

#include <QStringList>
#include <QSysInfo>
#include <QtGlobal>

namespace fusion::core {

QString describeBuild(const BuildInfo& info)
{
    QString text = QStringLiteral("Fusion Live Studio ") + info.version;
    if (info.buildNumber > 0) {
        text += QStringLiteral(" build %1").arg(info.buildNumber);
    }
    QStringList details;
    if (!info.commit.isEmpty()) {
        details << (info.localChanges ? info.commit + QStringLiteral(" with local changes") : info.commit);
    }
    if (!info.buildType.isEmpty()) {
        details << info.buildType;
    }
    if (!details.isEmpty()) {
        text += QStringLiteral(" (") + details.join(QStringLiteral(", ")) + QLatin1Char(')');
    }
    return text;
}

QString describeRuntime()
{
    return QStringLiteral("Qt %1 (built with %2), %3, %4")
        .arg(QString::fromLatin1(qVersion()), QStringLiteral(QT_VERSION_STR), QSysInfo::prettyProductName(),
             QSysInfo::currentCpuArchitecture());
}

} // namespace fusion::core
