#include "core/health_report.h"

#include <QStringList>

#include <cmath>

namespace fusion::core {
namespace {

// Whole numbers without decimals, others with one ("60", "59.9").
QString fps(double value)
{
    const double rounded = std::round(value * 10.0) / 10.0;
    return QString::number(rounded, 'f', rounded == std::floor(rounded) ? 0 : 1);
}

QString shortName(const QString& name)
{
    const QString simplified = name.simplified();
    return simplified.size() <= kHealthNameLength ? simplified
                                                   : simplified.left(kHealthNameLength - 1) + QChar(0x2026);
}

} // namespace

QString formatHealthReport(const HealthReport& report)
{
    QString line = QStringLiteral("Health: CPU %1%, RAM %2 MB; Program %3/%4 fps")
                       .arg(std::lround(report.cpuPercent))
                       .arg(report.residentBytes / (1024 * 1024))
                       .arg(fps(report.programFps), fps(report.programTargetFps));
    if (report.uiFps) {
        line += QStringLiteral("; UI %1 fps").arg(fps(*report.uiFps));
    }
    if (report.sources.empty()) {
        return line;
    }
    QStringList sources;
    for (const SourceHealth& source : report.sources) {
        QString entry = shortName(source.name) + QLatin1Char(' ') + fps(source.pipelineFps);
        if (source.displayFps) {
            entry += QLatin1Char('/') + fps(*source.displayFps);
        }
        sources << entry;
    }
    return line + QStringLiteral("; sources (pipeline/display fps): ") + sources.join(QStringLiteral(", "));
}

} // namespace fusion::core
