#include "document/open_fonts.h"

#include "core/folder_usage.h"
#include "core/logging.h"

#include <QDir>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <array>
#include <utility>

namespace fusion::document {

namespace {

constexpr int kTimeoutMs = 10000;
constexpr qint64 kMaxFontBytes = 30 * 1024 * 1024; // Chinese and Japanese fonts are large
constexpr int kMaxNames = 30;
const QString kComplete = QStringLiteral("complete"); // written after the last file of a font

QString fileName(bool bold, bool italic)
{
    return QStringLiteral("%1%2.ttf").arg(bold ? QStringLiteral("bold") : QStringLiteral("regular"),
                                          italic ? QStringLiteral("-italic") : QString());
}

bool isTrueType(const QByteArray& data)
{
    return data.startsWith(QByteArray::fromRawData("\0\1\0\0", 4)) || data.startsWith("OTTO") || data.startsWith("true");
}

} // namespace

QList<FontCandidate> fontCandidates(const QString& name)
{
    // Made to have the same letter widths, so lines break as in the original.
    static const QHash<QString, QString> sameWidths = {
        {QStringLiteral("calibri"), QStringLiteral("Carlito")},
        {QStringLiteral("calibri light"), QStringLiteral("Carlito")},
        {QStringLiteral("cambria"), QStringLiteral("Caladea")},
        {QStringLiteral("georgia"), QStringLiteral("Gelasio")},
        {QStringLiteral("arial"), QStringLiteral("Arimo")},
        {QStringLiteral("helvetica"), QStringLiteral("Arimo")},
        {QStringLiteral("times new roman"), QStringLiteral("Tinos")},
        {QStringLiteral("courier new"), QStringLiteral("Cousine")},
    };
    const QString clean = name.simplified();
    if (clean.isEmpty()) {
        return {};
    }
    if (const auto same = sameWidths.constFind(clean.toLower()); same != sameWidths.constEnd()) {
        return {{*same, 400}};
    }
    QList<FontCandidate> candidates{{clean, 400}};
    static const std::array<std::pair<QString, int>, 11> weights = {{
        {QStringLiteral("extralight|extra light|ultralight|ultra light"), 200},
        {QStringLiteral("extrabold|extra bold|ultrabold|ultra bold"), 800},
        {QStringLiteral("semibold|semi bold|demibold|demi bold|demi"), 600},
        {QStringLiteral("thin|hairline"), 100},
        {QStringLiteral("light"), 300},
        {QStringLiteral("regular|normal|book"), 400},
        {QStringLiteral("medium"), 500},
        {QStringLiteral("bold"), 700},
        {QStringLiteral("black|heavy"), 900},
        {QStringLiteral("display"), 400},
        {QStringLiteral("text"), 400},
    }};
    for (const auto& [words, weight] : weights) {
        static const QString pattern = QStringLiteral("^(.+?)[ -](?:%1)$");
        const QRegularExpression expression(pattern.arg(words), QRegularExpression::CaseInsensitiveOption);
        if (const auto match = expression.match(clean); match.hasMatch()) {
            candidates.append({match.captured(1), weight});
            break;
        }
    }
    return candidates;
}

struct OpenFonts::Search {
    Found found;
    int open = 0; // names being looked for
    QPointer<QObject> context;
    std::function<void(const Found&)> done;
};

OpenFonts::OpenFonts(QString directory, FontCatalog catalog)
    : m_directory(std::move(directory)), m_catalog(std::move(catalog)), m_network(std::make_unique<QNetworkAccessManager>())
{
    m_network->setTransferTimeout(kTimeoutMs);
    // A font must come from where it was looked up.
    m_network->setRedirectPolicy(QNetworkRequest::SameOriginRedirectPolicy);
}

OpenFonts::~OpenFonts() = default;

void OpenFonts::find(const QStringList& names, QObject* context, std::function<void(const Found&)> done)
{
    const auto search = std::make_shared<Search>();
    search->context = context;
    search->done = std::move(done);
    QStringList wanted = names;
    wanted.removeDuplicates();
    wanted = wanted.first(std::min<qsizetype>(kMaxNames, wanted.size()));
    search->open = static_cast<int>(wanted.size()) + 1;
    for (const QString& name : std::as_const(wanted)) {
        tryNext(search, name, fontCandidates(name));
    }
    QTimer::singleShot(0, this, [this, search]() { finish(search); }); // never within find
}

void OpenFonts::finish(const std::shared_ptr<Search>& search)
{
    if (--search->open == 0 && search->context) {
        search->found.missing.sort();
        search->found.unreachable.sort();
        search->done(search->found);
    }
}

void OpenFonts::clear()
{
    const core::FolderUsage removed = core::removeFolderContents(m_directory);
    qCInfo(lcMedia).noquote() << "Downloaded fonts removed:" << removed.files << "files," << core::sizeText(removed.bytes);
}

QString OpenFonts::folder(const FontCandidate& font) const
{
    // Names come from documents: only letters and digits reach the file system.
    QString name = font.family.toLower();
    static const QRegularExpression other(QStringLiteral("[^\\p{L}\\p{N}]+"));
    name.replace(other, QStringLiteral("-"));
    return QDir(m_directory).filePath(QStringLiteral("%1-%2").arg(name.left(80)).arg(font.weight));
}

QList<FontFile> OpenFonts::stored(const QString& name, const FontCandidate& font) const
{
    const QDir directory(folder(font));
    QList<FontFile> files;
    if (!directory.exists(kComplete)) {
        return files;
    }
    for (const bool bold : {false, true}) {
        for (const bool italic : {false, true}) {
            QFile file(directory.filePath(fileName(bold, italic)));
            if (file.open(QIODevice::ReadOnly)) {
                files.append({name, bold, italic, file.readAll()});
            }
        }
    }
    return files;
}

void OpenFonts::tryNext(const std::shared_ptr<Search>& search, const QString& name, QList<FontCandidate> candidates)
{
    while (!candidates.isEmpty()) {
        const FontCandidate font = candidates.takeFirst();
        if (const QList<FontFile> files = stored(name, font); !files.isEmpty()) {
            search->found.files.append(files);
            finish(search);
            return;
        }
        const QString family = font.family.toLower();
        if (m_unknown.contains(family)) {
            continue;
        }
        if (!m_downloads) {
            search->found.unreachable.append(name);
            finish(search);
            return;
        }
        const int bold = std::max(700, font.weight);
        const QString axes = bold == font.weight
                                 ? QStringLiteral(":ital,wght@0,%1;1,%1").arg(bold)
                                 : QStringLiteral(":ital,wght@0,%1;0,%2;1,%1;1,%2").arg(font.weight).arg(bold);
        QUrl url(m_catalog.styles);
        url.setQuery(QStringLiteral("family=") + QString::fromLatin1(QUrl::toPercentEncoding(font.family)) + axes);
        QNetworkRequest request(url);
        // Not a browser: complete TrueType files instead of parts for a page.
        request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("FusionLiveStudio"));
        QNetworkReply* reply = m_network->get(request);
        connect(reply, &QNetworkReply::finished, this, [this, search, name, candidates, font, family, reply]() {
            reply->deleteLater();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status == 400 || status == 404) {
                m_unknown.insert(family);
                tryNext(search, name, candidates);
                return;
            }
            if (reply->error() != QNetworkReply::NoError) {
                qCWarning(lcMedia).noquote() << "Font" << name << "not looked up:" << reply->errorString();
                search->found.unreachable.append(name);
                finish(search);
                return;
            }
            const QList<Style> styles = parse(QString::fromUtf8(reply->readAll()), font.weight);
            if (styles.isEmpty()) { // known, but not free
                m_unknown.insert(family);
                tryNext(search, name, candidates);
                return;
            }
            download(search, name, font, styles);
        });
        return;
    }
    search->found.missing.append(name);
    finish(search);
}

QList<OpenFonts::Style> OpenFonts::parse(const QString& css, int weight) const
{
    static const QRegularExpression face(QStringLiteral("@font-face\\s*\\{([^}]*)\\}"));
    static const QRegularExpression address(QStringLiteral("url\\(([^)]+)\\)"));
    static const QRegularExpression weightValue(QStringLiteral("font-weight:\\s*(\\d+)"));
    QList<Style> styles;
    for (auto it = face.globalMatch(css); it.hasNext();) {
        const QString text = it.next().captured(1);
        const QString url = address.match(text).captured(1).remove(u'\'').remove(u'"');
        if (!url.startsWith(m_catalog.files)) {
            continue;
        }
        const int value = weightValue.match(text).captured(1).toInt();
        const Style style{url, value > weight, text.contains(QStringLiteral("italic"))};
        const bool known = std::any_of(styles.cbegin(), styles.cend(), [&](const Style& other) {
            return other.bold == style.bold && other.italic == style.italic;
        });
        if (!known) {
            styles.append(style);
        }
    }
    return styles;
}

void OpenFonts::download(const std::shared_ptr<Search>& search, const QString& name, const FontCandidate& font,
                         const QList<Style>& styles)
{
    struct Files {
        qsizetype open;
        bool failed = false;
    };
    const auto files = std::make_shared<Files>(Files{styles.size()});
    const QDir directory(folder(font));
    if (!QDir().mkpath(directory.path())) {
        qCWarning(lcMedia).noquote() << "Cannot create the folder for fonts" << directory.path();
    }
    for (const Style& style : styles) {
        QNetworkReply* reply = m_network->get(QNetworkRequest(QUrl(style.url)));
        connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64 total) {
            if (std::max(received, total) > kMaxFontBytes) {
                reply->abort();
            }
        });
        connect(reply, &QNetworkReply::finished, this, [this, search, name, font, style, files, directory, reply]() {
            reply->deleteLater();
            const QByteArray data = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
            QSaveFile file(directory.filePath(fileName(style.bold, style.italic)));
            if (!isTrueType(data) || !file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
                qCWarning(lcMedia).noquote() << "Font" << name << "not downloaded:" << reply->errorString() << file.errorString();
                files->failed = true;
            }
            if (--files->open > 0) {
                return;
            }
            QFile complete(directory.filePath(kComplete));
            if (files->failed || !complete.open(QIODevice::WriteOnly)) {
                search->found.unreachable.append(name);
            } else {
                complete.close();
                qCInfo(lcMedia).noquote() << "Downloaded font" << font.family << "for" << name;
                search->found.files.append(stored(name, font));
            }
            finish(search);
        });
    }
}

} // namespace fusion::document
