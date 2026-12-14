#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>

class QNetworkAccessManager;

namespace fusion::document {

// Where free fonts are looked up.
struct FontCatalog {
    // Answers with style sheets in the form of the Google Fonts CSS API.
    QString styles = QStringLiteral("https://fonts.googleapis.com/css2");
    // Only files below this address are taken. Google also knows names like "Calibri" and then
    // sends the original from fonts.gstatic.com/l/, which is licensed to Google alone; the free
    // fonts of the catalog (OFL, Apache-2.0, UFL) are below /s/.
    QString files = QStringLiteral("https://fonts.gstatic.com/s/");
};

// A font of the catalog that can stand for a font named in a document.
struct FontCandidate {
    QString family;     // in the catalog
    int weight = 400;   // for regular text
    bool operator==(const FontCandidate&) const = default;
};

// In the order to try: a free font with the same letter widths (Calibri: Carlito), the font
// itself, and for names like "Montserrat SemiBold" the weight of the family.
[[nodiscard]] QList<FontCandidate> fontCandidates(const QString& name);

struct FontFile {
    QString name; // as in the document
    bool bold = false;
    bool italic = false;
    QByteArray data; // TrueType
};

// Free fonts for documents that use fonts this computer does not have. Downloaded once from
// Google Fonts and kept in a folder of the application, never installed in the system. Only
// the names of fonts are sent. Use on one thread with an event loop.
class OpenFonts : public QObject {
    Q_OBJECT

public:
    struct Found {
        QList<FontFile> files;
        QStringList missing;     // not in the catalog
        QStringList unreachable; // the catalog did not answer, or downloads are off
    };

    explicit OpenFonts(QString directory, FontCatalog catalog = {});
    ~OpenFonts() override;

    // Off: only fonts downloaded before are used.
    void setDownloads(bool on) { m_downloads = on; }
    [[nodiscard]] bool downloads() const { return m_downloads; }

    // Folder of the downloaded fonts (cache, user request 2026-12-14).
    [[nodiscard]] const QString& directory() const { return m_directory; }
    // Removes the downloaded fonts; they are downloaded again when a presentation needs
    // them. Only while no conversion runs (PresentationConverter::clearCache).
    void clear();

    // Calls done once, later, unless context is destroyed first.
    void find(const QStringList& names, QObject* context, std::function<void(const Found&)> done);

private:
    struct Search;
    struct Style {
        QString url;
        bool bold = false;
        bool italic = false;
    };

    void tryNext(const std::shared_ptr<Search>& search, const QString& name, QList<FontCandidate> candidates);
    void download(const std::shared_ptr<Search>& search, const QString& name, const FontCandidate& font,
                  const QList<Style>& styles);
    [[nodiscard]] QList<Style> parse(const QString& css, int weight) const;
    [[nodiscard]] QString folder(const FontCandidate& font) const;
    [[nodiscard]] QList<FontFile> stored(const QString& name, const FontCandidate& font) const;
    void finish(const std::shared_ptr<Search>& search);

    const QString m_directory;
    const FontCatalog m_catalog;
    bool m_downloads = true;
    std::unique_ptr<QNetworkAccessManager> m_network;
    QSet<QString> m_unknown; // not in the catalog, as far as asked since the start
};

} // namespace fusion::document
