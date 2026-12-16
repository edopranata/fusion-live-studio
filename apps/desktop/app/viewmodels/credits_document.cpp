#include "credits_document.h"

#include <QJsonObject>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

#include <algorithm>
#include <utility>
#include <vector>

namespace fusion::ui::credits {

void setPixelSize(QTextCharFormat& format, int pixels)
{
    QFont font;
    font.setPixelSize(std::max(1, pixels));
    format.setFont(font, QTextCharFormat::FontPropertiesSpecifiedOnly);
}

namespace {

const QString kLine = QStringLiteral("line");
const QString kHeading = QStringLiteral("heading");
const QString kPair = QStringLiteral("pair");

bool validColor(const QString& color)
{
    static const QRegularExpression kPattern(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    return kPattern.match(color).hasMatch();
}

QString validType(const QString& type)
{
    return type == kHeading || type == kPair ? type : kLine;
}

QString typeOf(const QTextBlockFormat& format)
{
    return validType(format.property(kTypeProperty).toString());
}

QString alignOf(const QTextBlockFormat& format)
{
    if (typeOf(format) == kPair) {
        return QStringLiteral("center"); // drawn in two columns, whatever the alignment
    }
    const Qt::Alignment align = format.alignment() & Qt::AlignHorizontal_Mask;
    if (align & Qt::AlignHCenter) {
        return QStringLiteral("center");
    }
    if (align & Qt::AlignRight) {
        return QStringLiteral("right");
    }
    if (align & (Qt::AlignLeft | Qt::AlignJustify)) {
        return QStringLiteral("left");
    }
    return QStringLiteral("center"); // not set: a pasted line
}

Qt::Alignment alignment(const QString& align)
{
    if (align == QStringLiteral("left")) {
        return Qt::AlignLeft;
    }
    if (align == QStringLiteral("right")) {
        return Qt::AlignRight;
    }
    return Qt::AlignHCenter;
}

QTextBlockFormat blockFormat(const QString& type, const QString& align, const Look& look)
{
    QTextBlockFormat format;
    format.setProperty(kTypeProperty, type);
    format.setAlignment(type == kPair ? Qt::AlignLeft : alignment(align));
    if (type == kHeading) {
        format.setTopMargin(look.basePixelSize * 0.5);
    }
    if (type == kPair) {
        format.setTabPositions({QTextOption::Tab(look.nameTab, QTextOption::LeftTab)});
    }
    return format;
}

int sizeOf(const QTextCharFormat& format)
{
    bool ok = false;
    const int size = format.property(kSizeProperty).toInt(&ok);
    return ok ? std::clamp(size, 25, 400) : 100;
}

QString colorOf(const QTextCharFormat& format)
{
    const QString color = format.property(kColorProperty).toString();
    return validColor(color) ? color.toLower() : QString();
}

QTextCharFormat charFormat(bool bold, bool italic, bool underline, int size, const QString& color, const Look& look)
{
    QTextCharFormat format;
    format.setFontWeight(bold ? QFont::Bold : QFont::Normal);
    format.setFontItalic(italic);
    format.setFontUnderline(underline);
    format.setProperty(kSizeProperty, size);
    setPixelSize(format, std::max(1, look.basePixelSize * size / 100));
    format.setProperty(kColorProperty, color);
    format.setForeground(validColor(color) ? QColor(color) : look.color);
    return format;
}

QTextCharFormat clean(const QTextCharFormat& format, const Look& look)
{
    // A pasted link is underlined by its look, not by the writer.
    return charFormat(format.fontWeight() >= QFont::DemiBold, format.fontItalic(), format.fontUnderline() && !format.isAnchor(),
                      sizeOf(format), colorOf(format), look);
}

QJsonObject run(const QString& text, const QTextCharFormat& format)
{
    QJsonObject result{{QStringLiteral("text"), text}};
    if (format.fontWeight() >= QFont::DemiBold) {
        result.insert(QStringLiteral("bold"), true);
    }
    if (format.fontItalic()) {
        result.insert(QStringLiteral("italic"), true);
    }
    if (format.fontUnderline()) {
        result.insert(QStringLiteral("underline"), true);
    }
    if (const int size = sizeOf(format); size != 100) {
        result.insert(QStringLiteral("size"), size);
    }
    if (const QString color = colorOf(format); !color.isEmpty()) {
        result.insert(QStringLiteral("color"), color);
    }
    return result;
}

// Appends a run, or lengthens the last one when it looks the same.
void append(QJsonArray& runs, const QJsonObject& next)
{
    if (next.value(QStringLiteral("text")).toString().isEmpty()) {
        return;
    }
    if (!runs.isEmpty()) {
        QJsonObject last = runs.last().toObject();
        QJsonObject withoutText = last;
        withoutText.remove(QStringLiteral("text"));
        QJsonObject nextWithoutText = next;
        nextWithoutText.remove(QStringLiteral("text"));
        if (withoutText == nextWithoutText) {
            last.insert(QStringLiteral("text"),
                        last.value(QStringLiteral("text")).toString() + next.value(QStringLiteral("text")).toString());
            runs[runs.size() - 1] = last;
            return;
        }
    }
    runs.append(next);
}

QString plainText(QString text)
{
    text.replace(QChar::LineSeparator, u' ');
    text.replace(QChar::ParagraphSeparator, u' ');
    text.replace(QChar::Nbsp, u' ');
    text.remove(QChar::ObjectReplacementCharacter); // pictures
    return text;
}

} // namespace

void load(QTextDocument& document, const QJsonArray& blocks, const Look& look)
{
    document.clear();
    QTextCursor cursor(&document);
    cursor.beginEditBlock();
    bool first = true;
    const auto insertRuns = [&](const QJsonArray& runs) {
        for (const QJsonValue& value : runs) {
            const QJsonObject r = value.toObject();
            cursor.insertText(r.value(QStringLiteral("text")).toString(),
                              charFormat(r.value(QStringLiteral("bold")).toBool(), r.value(QStringLiteral("italic")).toBool(),
                                         r.value(QStringLiteral("underline")).toBool(),
                                         r.value(QStringLiteral("size")).toInt(100), r.value(QStringLiteral("color")).toString(),
                                         look));
        }
    };
    const QTextCharFormat plain = charFormat(false, false, false, 100, {}, look);
    for (const QJsonValue& value : blocks) {
        const QJsonObject b = value.toObject();
        const QString type = validType(b.value(QStringLiteral("type")).toString());
        const QTextBlockFormat format = blockFormat(type, b.value(QStringLiteral("align")).toString(), look);
        if (first) {
            cursor.setBlockFormat(format);
            cursor.setBlockCharFormat(plain);
            first = false;
        } else {
            cursor.insertBlock(format, plain);
        }
        insertRuns(b.value(QStringLiteral("runs")).toArray());
        if (type == kPair) {
            cursor.insertText(QStringLiteral("\t"), plain);
            insertRuns(b.value(QStringLiteral("runs2")).toArray());
        }
    }
    if (first) {
        cursor.setBlockFormat(blockFormat(kLine, QStringLiteral("center"), look));
        cursor.setBlockCharFormat(plain);
    }
    cursor.endEditBlock();
}

QJsonArray blocks(const QTextDocument& document)
{
    QJsonArray result;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        const QString type = typeOf(block.blockFormat());
        QJsonArray runs;
        QJsonArray names;
        bool inName = false;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid()) {
                continue;
            }
            const QString text = plainText(fragment.text());
            if (type != kPair) {
                QString flat = text;
                append(runs, run(flat.replace(u'\t', u' '), fragment.charFormat()));
                continue;
            }
            // Role, tab, name: the first tab of the line starts the name.
            const qsizetype tab = inName ? -1 : text.indexOf(u'\t');
            QString before = tab < 0 ? text : text.left(tab);
            QString after = tab < 0 ? QString() : text.mid(tab + 1);
            append(inName ? names : runs, run(before.replace(u'\t', u' '), fragment.charFormat()));
            if (tab >= 0) {
                inName = true;
                append(names, run(after.replace(u'\t', u' '), fragment.charFormat()));
            }
        }
        QJsonObject out{{QStringLiteral("type"), type}, {QStringLiteral("align"), alignOf(block.blockFormat())},
                        {QStringLiteral("runs"), runs}};
        if (type == kPair) {
            out.insert(QStringLiteral("runs2"), names);
        }
        result.append(out);
    }
    return result;
}

bool normalize(QTextDocument& document, const Look& look)
{
    // Collected first: changing a format merges and splits the fragments being walked.
    struct Change {
        int start;
        int end;
        QTextCharFormat format;
    };
    std::vector<std::pair<int, QTextBlockFormat>> lines;
    std::vector<std::pair<int, QTextCharFormat>> lineChars;
    std::vector<Change> runs;
    // Pictures and other objects (pasted) cannot be credits: taken out first.
    std::vector<int> objects;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        const QString text = block.text();
        for (qsizetype i = 0; i < text.size(); ++i) {
            if (text.at(i) == QChar::ObjectReplacementCharacter) {
                objects.push_back(block.position() + static_cast<int>(i));
            }
        }
    }
    QTextCursor cursor(&document);
    cursor.beginEditBlock();
    for (auto it = objects.rbegin(); it != objects.rend(); ++it) {
        cursor.setPosition(*it);
        cursor.deleteChar();
    }
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        const QTextBlockFormat wanted = blockFormat(typeOf(block.blockFormat()), alignOf(block.blockFormat()), look);
        if (block.blockFormat() != wanted) {
            lines.emplace_back(block.position(), wanted);
        }
        if (const QTextCharFormat format = clean(block.charFormat(), look); block.charFormat() != format) {
            lineChars.emplace_back(block.position(), format);
        }
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid()) {
                continue;
            }
            if (const QTextCharFormat format = clean(fragment.charFormat(), look); fragment.charFormat() != format) {
                runs.push_back({fragment.position(), fragment.position() + fragment.length(), format});
            }
        }
    }
    for (const auto& [position, format] : lines) {
        cursor.setPosition(position);
        cursor.setBlockFormat(format);
    }
    for (const auto& [position, format] : lineChars) {
        cursor.setPosition(position);
        cursor.setBlockCharFormat(format);
    }
    for (const Change& change : runs) {
        cursor.setPosition(change.start);
        cursor.setPosition(change.end, QTextCursor::KeepAnchor);
        cursor.setCharFormat(change.format);
    }
    cursor.endEditBlock();
    return !objects.empty() || !lines.empty() || !lineChars.empty() || !runs.empty();
}

} // namespace fusion::ui::credits
