#pragma once

#include "core/result.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QThread>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace fusion::document {

// A program that turns a presentation into a PDF, one page per slide.
class SlideProgram {
public:
    virtual ~SlideProgram() = default;
    // Name in the application settings ("slide_converter").
    [[nodiscard]] virtual QString id() const = 0;
    // Shown while the presentation with this file name is being converted.
    [[nodiscard]] virtual QString waitingMessage(const QString& name) const = 0;
    // Blocks until the PDF is written; called on the converter's thread. The presentation is
    // a copy made for this call. Must return soon after cancelled becomes true. The result is a
    // notice for the user about what differs from the original; mostly empty.
    virtual core::Result<QString> convert(const QString& presentation, const QString& pdf,
                                          const std::atomic<bool>& cancelled) = 0;
};

// Microsoft PowerPoint, driven by AppleScript (macOS); on other systems it reports that it
// cannot be used yet.
[[nodiscard]] std::unique_ptr<SlideProgram> powerPoint();

using SlidePrograms = std::vector<std::unique_ptr<SlideProgram>>;

// Converts presentations (PPTX) to PDF for document inputs, one at a time on a thread of its
// own, so other documents go on meanwhile. The PDFs are kept: the same file is converted
// again only after it has changed. Each program has its own PDFs.
// All functions may be called on any thread.
class PresentationConverter : public QObject {
    Q_OBJECT

public:
    // programs: at least one; the first is used until another is chosen. directory: where the
    // PDFs are kept; must belong to the application.
    PresentationConverter(SlidePrograms programs, QString directory);
    ~PresentationConverter() override; // gives up a conversion that is running

    // Chooses the program by its id for the next conversions; an unknown id means the first.
    void setProgram(const QString& id);
    [[nodiscard]] QString waitingMessage(const QString& presentation) const;

    // The PDF of the presentation as it is now, by the chosen program; empty if it has not been converted.
    [[nodiscard]] QString pdfFor(const QString& presentation) const;
    // Notice of the program about this PDF, e.g. fonts that were replaced; mostly empty.
    [[nodiscard]] static QString noticeFor(const QString& pdf);
    // Converts the file unless that is done (or again is true) or already waiting; converted
    // follows in any case.
    void convert(const QString& presentation, bool again = false);

    // The PDF an input shows now. The file may have changed since.
    void setShown(const QString& presentation, const QString& pdf);
    [[nodiscard]] QString shown(const QString& presentation) const;

    // Folder of the kept PDFs (cache, user request 2026-12-14).
    [[nodiscard]] const QString& directory() const { return m_directory; }
    // Removes the kept PDFs but those shown now; alsoWhileIdle runs meanwhile (the fonts the
    // conversions use). Nothing is removed while a conversion runs: false then.
    bool clearCache(const std::function<void()>& alsoWhileIdle = {});

signals:
    // Emitted on the converter's thread. error is empty if pdfFor has a result.
    void converted(const QString& presentation, const QString& error);

private:
    [[nodiscard]] SlideProgram& program() const { return *m_programs[m_chosen]; }
    [[nodiscard]] QString target(const QString& presentation, const SlideProgram& by) const;
    core::Result<void> run(const QString& presentation, bool again);
    void removeOld() const;

    const SlidePrograms m_programs;
    std::atomic<std::size_t> m_chosen{0};
    const QString m_directory;
    std::atomic<bool> m_cancelled{false};
    mutable std::mutex m_mutex;
    QSet<QString> m_waiting;          // guarded by m_mutex
    QHash<QString, QString> m_shown;  // guarded by m_mutex
    QThread m_thread;
    QObject* m_context; // lives on m_thread
};

} // namespace fusion::document
