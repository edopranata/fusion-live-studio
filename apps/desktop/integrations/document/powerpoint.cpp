#include "document/presentation_converter.h"

#include "core/logging.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>

namespace fusion::document {

using core::ErrorCode;
using core::makeError;

namespace {

const QString kModule = QStringLiteral("document");

QString tr(const char* text)
{
    return QCoreApplication::translate("fusion::document::PowerPoint", text);
}

#if defined(Q_OS_MACOS)

constexpr int kTimeoutMs = 5 * 60 * 1000; // includes the user answering macOS

// Arguments: the presentation, the PDF, and the presentation's name without extension (unique).
// Only that presentation is closed, and PowerPoint only quits if it was not running.
constexpr auto kScript = R"(
on run argv
	set sourceFile to POSIX file (item 1 of argv)
	set targetFile to POSIX file (item 2 of argv)
	set deckName to item 3 of argv
	set wasRunning to application id "com.microsoft.Powerpoint" is running
	with timeout of 290 seconds
		tell application id "com.microsoft.Powerpoint"
			set deck to missing value
			try
				open sourceFile
				repeat 240 times
					repeat with i from 1 to (count of presentations)
						if name of presentation i starts with deckName then
							set deck to presentation i
							exit repeat
						end if
					end repeat
					if deck is not missing value then exit repeat
					delay 0.5
				end repeat
				if deck is missing value then error "The presentation did not open." number 1001
				save deck in targetFile as save as PDF
				close deck saving no
			on error message number code
				try
					if deck is not missing value then close deck saving no
				end try
				try
					if not wasRunning and (count of presentations) is 0 then quit
				end try
				error message number code
			end try
			if not wasRunning and (count of presentations) is 0 then quit
		end tell
	end timeout
end run
)";

class PowerPoint final : public SlideProgram {
public:
    [[nodiscard]] QString id() const override { return QStringLiteral("powerpoint"); }
    [[nodiscard]] QString waitingMessage(const QString& name) const override
    {
        return tr("'%1' is being converted with Microsoft PowerPoint. Allow it if macOS or PowerPoint asks.").arg(name);
    }
    core::Result<QString> convert(const QString& presentation, const QString& pdf,
                               const std::atomic<bool>& cancelled) override
    {
        const QString app = QStringLiteral("/Applications/Microsoft PowerPoint.app");
        if (!QFileInfo::exists(app) && !QFileInfo::exists(QDir::homePath() + app)) {
            return makeError(ErrorCode::NotFound, kModule, tr("Microsoft PowerPoint is not installed."),
                             tr("Install it, choose the built-in converter in Application Settings, or save the presentation as PDF and add that."));
        }
        // A process of its own, so a PowerPoint that does not answer can be given up.
        QProcess script;
        script.start(QStringLiteral("/usr/bin/osascript"),
                     {QStringLiteral("-e"), QString::fromLatin1(kScript), presentation, pdf,
                      QFileInfo(presentation).completeBaseName()});
        for (int waited = 0; !script.waitForFinished(200); waited += 200) {
            if (script.state() == QProcess::NotRunning) {
                break; // did not start
            }
            if (cancelled || waited > kTimeoutMs) {
                script.kill();
                script.waitForFinished(1000);
                return makeError(ErrorCode::IoError, kModule, tr("Microsoft PowerPoint did not answer."),
                                 tr("Look for a question in PowerPoint, then choose Reload Document."));
            }
        }
        if (script.error() != QProcess::UnknownError || script.exitStatus() != QProcess::NormalExit) {
            return makeError(ErrorCode::IoError, kModule, tr("Microsoft PowerPoint cannot be controlled."));
        }
        if (script.exitCode() == 0) {
            return QString();
        }
        const QString output = QString::fromUtf8(script.readAllStandardError()).trimmed();
        qCWarning(lcMedia).noquote() << "PowerPoint script failed:" << output;
        if (output.contains(QStringLiteral("(-1743)"))) {
            return makeError(ErrorCode::IoError, kModule, tr("macOS does not let Fusion Live Studio control PowerPoint."),
                             tr("Allow it in System Settings > Privacy & Security > Automation, then choose "
                                "Reload Document."));
        }
        return makeError(ErrorCode::IoError, kModule, tr("Microsoft PowerPoint could not convert the presentation."),
                         tr("Without a license PowerPoint does not save. Choose the built-in converter in "
                            "Application Settings, or save it as PDF and add that."));
    }
};

#else

class NoSlideProgram final : public SlideProgram {
public:
    [[nodiscard]] QString id() const override { return QStringLiteral("powerpoint"); }
    [[nodiscard]] QString waitingMessage(const QString& name) const override
    {
        return tr("'%1' is being converted with Microsoft PowerPoint. Allow it if macOS or PowerPoint asks.").arg(name);
    }
    core::Result<QString> convert(const QString&, const QString&, const std::atomic<bool>&) override
    {
        return makeError(ErrorCode::NotFound, kModule, tr("Microsoft PowerPoint cannot be used on this system yet."),
                         tr("Choose the built-in converter in Application Settings, or save the presentation as PDF."));
    }
};

#endif

} // namespace

std::unique_ptr<SlideProgram> powerPoint()
{
#if defined(Q_OS_MACOS)
    return std::make_unique<PowerPoint>();
#else
    return std::make_unique<NoSlideProgram>();
#endif
}

} // namespace fusion::document
