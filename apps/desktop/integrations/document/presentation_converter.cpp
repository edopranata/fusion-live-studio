#include "document/presentation_converter.h"

#include "core/folder_usage.h"
#include "core/logging.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QUuid>

#include <utility>

namespace fusion::document {

using core::ErrorCode;
using core::makeError;

namespace {

const QString kModule = QStringLiteral("document");
// Raise it when conversions give a better result: everything is converted once more.
const QString kFormat = QStringLiteral("2|");
constexpr int kKeptDays = 90; // since the PDF was last shown

QString noticeFile(const QString& pdf)
{
    return pdf + QStringLiteral(".txt");
}

} // namespace

PresentationConverter::PresentationConverter(SlidePrograms programs, QString directory)
    : m_programs(std::move(programs)), m_directory(std::move(directory)), m_context(new QObject)
{
    m_thread.setObjectName(QStringLiteral("fusion-slides"));
    m_context->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_context, &QObject::deleteLater);
    m_thread.start(QThread::LowPriority);
    QMetaObject::invokeMethod(m_context, [this]() { removeOld(); }, Qt::QueuedConnection);
}

PresentationConverter::~PresentationConverter()
{
    m_cancelled = true;
    m_thread.quit();
    m_thread.wait();
}

void PresentationConverter::setProgram(const QString& id)
{
    std::size_t chosen = 0;
    for (std::size_t i = 0; i < m_programs.size(); ++i) {
        if (m_programs[i]->id() == id) {
            chosen = i;
        }
    }
    m_chosen = chosen;
}

QString PresentationConverter::waitingMessage(const QString& presentation) const
{
    return program().waitingMessage(QFileInfo(presentation).fileName());
}

QString PresentationConverter::target(const QString& presentation, const SlideProgram& by) const
{
    const QFileInfo info(presentation);
    if (!info.isFile()) {
        return {};
    }
    const QString version = kFormat + by.id() + u'|' + info.absoluteFilePath() + u'|' + QString::number(info.size()) + u'|' +
                            QString::number(info.lastModified().toMSecsSinceEpoch());
    const QByteArray name = QCryptographicHash::hash(version.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QDir(m_directory).filePath(QString::fromLatin1(name) + QStringLiteral(".pdf"));
}

QString PresentationConverter::pdfFor(const QString& presentation) const
{
    const QString pdf = target(presentation, program());
    return !pdf.isEmpty() && QFileInfo(pdf).size() > 0 ? pdf : QString();
}

QString PresentationConverter::noticeFor(const QString& pdf)
{
    QFile file(noticeFile(pdf));
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

void PresentationConverter::convert(const QString& presentation, bool again)
{
    {
        std::lock_guard lock(m_mutex);
        if (m_waiting.contains(presentation)) {
            return;
        }
        m_waiting.insert(presentation);
    }
    QMetaObject::invokeMethod(m_context, [this, presentation, again]() {
        if (m_cancelled) {
            return;
        }
        const core::Result<void> result = run(presentation, again);
        if (!result && !m_cancelled) {
            qCWarning(lcMedia).noquote() << result.error().toString();
        }
        {
            std::lock_guard lock(m_mutex);
            m_waiting.remove(presentation);
        }
        if (!m_cancelled) {
            emit converted(presentation, result ? QString() : result.error().userMessage());
        }
    }, Qt::QueuedConnection);
}

void PresentationConverter::setShown(const QString& presentation, const QString& pdf)
{
    {
        std::lock_guard lock(m_mutex);
        m_shown.insert(presentation, pdf);
    }
    for (const QString& path : {pdf, noticeFile(pdf)}) {
        QFile file(path);
        if (file.open(QIODevice::ReadWrite | QIODevice::ExistingOnly)) {
            file.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime); // see removeOld
        }
    }
}

QString PresentationConverter::shown(const QString& presentation) const
{
    std::lock_guard lock(m_mutex);
    return m_shown.value(presentation);
}

core::Result<void> PresentationConverter::run(const QString& presentation, bool again)
{
    const QString name = QFileInfo(presentation).fileName();
    SlideProgram& chosen = program(); // another may be chosen meanwhile
    const QString pdf = target(presentation, chosen);
    if (pdf.isEmpty()) {
        return makeError(ErrorCode::NotFound, kModule, tr("The document '%1' was not found.").arg(name));
    }
    if (!again && QFileInfo(pdf).size() > 0) {
        return {};
    }
    if (!QDir().mkpath(m_directory)) {
        return makeError(ErrorCode::IoError, kModule, tr("The folder for converted presentations cannot be created."));
    }
    // The program gets a copy under a name of its own: the user may have the presentation open
    // with changes not saved yet, and nothing may happen to that window.
    const QString base = QDir(m_directory).filePath(QStringLiteral("fusion-") +
                                                    QUuid::createUuid().toString(QUuid::WithoutBraces));
    const QString copy = base + u'.' + QFileInfo(presentation).suffix().toLower();
    const QString written = base + QStringLiteral(".pdf");
    if (!QFile::copy(presentation, copy)) {
        return makeError(ErrorCode::IoError, kModule, tr("The document '%1' cannot be read.").arg(name));
    }
    QFile::setPermissions(copy, QFile::ReadOwner | QFile::WriteOwner); // also of a read-only file
    qCInfo(lcMedia).noquote() << "Converting presentation" << name << "with" << chosen.id();
    QElapsedTimer time;
    time.start();
    const core::Result<QString> converted = chosen.convert(copy, written, m_cancelled);
    core::Result<void> result = converted ? core::Result<void>() : core::Result<void>(converted.error());
    QFile::remove(copy);
    if (result && QFileInfo(written).size() <= 0) {
        result = makeError(ErrorCode::IoError, kModule, tr("'%1' could not be converted: no PDF was written.").arg(name));
    }
    if (result) {
        QFile::remove(pdf);
        QFile::remove(noticeFile(pdf));
        if (!converted.value().isEmpty()) {
            qCWarning(lcMedia).noquote() << name << "-" << converted.value();
            QFile notice(noticeFile(pdf));
            if (!notice.open(QIODevice::WriteOnly) || notice.write(converted.value().toUtf8()) < 0) {
                qCWarning(lcMedia).noquote() << "Cannot store the notice about" << name;
            }
        }
    }
    if (result && !QFile::rename(written, pdf)) {
        result = makeError(ErrorCode::IoError, kModule, tr("The converted presentation '%1' cannot be stored.").arg(name));
    }
    QFile::remove(written);
    if (result) {
        qCInfo(lcMedia).noquote() << "Converted presentation" << name << "in" << time.elapsed() << "ms";
    }
    return result;
}

bool PresentationConverter::clearCache(const std::function<void()>& alsoWhileIdle)
{
    // Under the lock: no conversion can start meanwhile.
    std::lock_guard lock(m_mutex);
    if (!m_waiting.isEmpty()) {
        qCInfo(lcMedia) << "Cache not cleared: a presentation is being converted";
        return false;
    }
    QSet<QString> keep;
    for (const QString& pdf : std::as_const(m_shown)) {
        keep.insert(QFileInfo(pdf).absoluteFilePath());
        keep.insert(QFileInfo(noticeFile(pdf)).absoluteFilePath());
    }
    const core::FolderUsage removed = core::removeFolderContents(m_directory, keep);
    qCInfo(lcMedia).noquote() << "Converted presentations removed:" << removed.files << "files,"
                              << core::sizeText(removed.bytes) << "(" << m_shown.size() << "shown kept)";
    if (alsoWhileIdle) {
        alsoWhileIdle();
    }
    return true;
}

void PresentationConverter::removeOld() const
{
    const QDateTime now = QDateTime::currentDateTime();
    const QDir directory(m_directory);
    const QFileInfoList files = directory.entryInfoList(QDir::Files);
    for (const QFileInfo& file : files) {
        // Work files of a conversion that was cut off ("fusion-…") are of no use after a day.
        const int days = file.fileName().startsWith(QStringLiteral("fusion-")) ? 1 : kKeptDays;
        if (file.lastModified().daysTo(now) > days && !QFile::remove(file.absoluteFilePath())) {
            qCWarning(lcMedia).noquote() << "Cannot remove old converted presentation" << file.fileName();
        }
    }
}

} // namespace fusion::document
