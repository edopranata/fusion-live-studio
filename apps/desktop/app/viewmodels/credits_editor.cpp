#include "credits_editor.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>

#include <algorithm>

namespace fusion::ui {

namespace {

bool has(const QTextCharFormat& format, const QString& what)
{
    if (what == QStringLiteral("bold")) {
        return format.fontWeight() >= QFont::DemiBold;
    }
    if (what == QStringLiteral("italic")) {
        return format.fontItalic();
    }
    return format.fontUnderline();
}

} // namespace

CreditsEditor::CreditsEditor(QObject* parent) : QObject(parent) {}

QTextDocument* CreditsEditor::textDocument() const
{
    return m_document ? m_document->textDocument() : nullptr;
}

void CreditsEditor::setDocument(QQuickTextDocument* document)
{
    if (document == m_document) {
        return;
    }
    if (QTextDocument* old = textDocument()) {
        disconnect(old, nullptr, this, nullptr);
    }
    m_document = document;
    if (QTextDocument* doc = textDocument()) {
        connect(doc, &QTextDocument::contentsChanged, this, &CreditsEditor::onContentsChange);
    }
    emit documentChanged();
}

void CreditsEditor::setBasePixelSize(int size)
{
    size = std::clamp(size, 6, 96);
    if (size != m_look.basePixelSize) {
        m_look.basePixelSize = size;
        m_look.nameTab = size * 13;
        emit lookChanged();
        tidy();
    }
}

void CreditsEditor::setTextColor(const QColor& color)
{
    if (color != m_look.color) {
        m_look.color = color;
        emit lookChanged();
        tidy();
    }
}

void CreditsEditor::load(const QVariantList& blocks)
{
    QTextDocument* doc = textDocument();
    if (!doc) {
        return;
    }
    m_quiet = true;
    credits::load(*doc, QJsonValue::fromVariant(blocks).toArray(), m_look);
    doc->clearUndoRedoStacks();
    m_quiet = false;
}

QVariantList CreditsEditor::blocks() const
{
    const QTextDocument* doc = textDocument();
    return doc ? credits::blocks(*doc).toVariantList() : QVariantList{};
}

QVariantMap CreditsEditor::formatAt(int position) const
{
    QTextDocument* doc = textDocument();
    if (!doc) {
        return {};
    }
    QTextCursor cursor(doc);
    cursor.setPosition(std::clamp(position, 0, doc->characterCount() - 1));
    const QJsonObject block = credits::blocks(*doc).at(cursor.blockNumber()).toObject();
    const QTextCharFormat format = cursor.charFormat();
    bool ok = false;
    const int size = format.property(credits::kSizeProperty).toInt(&ok);
    return {
        {QStringLiteral("bold"), has(format, QStringLiteral("bold"))},
        {QStringLiteral("italic"), has(format, QStringLiteral("italic"))},
        {QStringLiteral("underline"), has(format, QStringLiteral("underline"))},
        {QStringLiteral("size"), ok ? size : 100},
        {QStringLiteral("color"), format.property(credits::kColorProperty).toString()},
        {QStringLiteral("align"), block.value(QStringLiteral("align")).toString()},
        {QStringLiteral("type"), block.value(QStringLiteral("type")).toString()},
    };
}

QTextCursor CreditsEditor::rangeCursor(int start, int end) const
{
    QTextDocument* doc = textDocument();
    const int last = doc->characterCount() - 1;
    QTextCursor cursor(doc);
    cursor.setPosition(std::clamp(std::min(start, end), 0, last));
    if (start == end) {
        cursor.select(QTextCursor::WordUnderCursor);
    } else {
        cursor.setPosition(std::clamp(std::max(start, end), 0, last), QTextCursor::KeepAnchor);
    }
    return cursor;
}

void CreditsEditor::mergeFormat(int start, int end, const QTextCharFormat& format)
{
    if (!textDocument()) {
        return;
    }
    QTextCursor cursor = rangeCursor(start, end);
    cursor.beginEditBlock();
    if (cursor.hasSelection()) {
        cursor.mergeCharFormat(format);
    }
    if (!cursor.hasSelection() || cursor.block().length() <= 1) {
        cursor.mergeBlockCharFormat(format); // what an empty line is typed in
    }
    cursor.endEditBlock();
}

void CreditsEditor::toggle(const QString& what, int start, int end)
{
    QTextDocument* doc = textDocument();
    if (!doc) {
        return;
    }
    const QTextCursor range = rangeCursor(start, end);
    bool all = true;
    if (range.hasSelection()) {
        for (int p = range.selectionStart() + 1; p <= range.selectionEnd() && all; ++p) {
            QTextCursor at(doc);
            at.setPosition(p);
            all = has(at.charFormat(), what);
        }
    } else {
        all = has(range.blockCharFormat(), what);
    }
    QTextCharFormat format;
    if (what == QStringLiteral("bold")) {
        format.setFontWeight(all ? QFont::Normal : QFont::Bold);
    } else if (what == QStringLiteral("italic")) {
        format.setFontItalic(!all);
    } else if (what == QStringLiteral("underline")) {
        format.setFontUnderline(!all);
    } else {
        return;
    }
    mergeFormat(start, end, format);
}

void CreditsEditor::setSize(int start, int end, int percent)
{
    percent = std::clamp(percent, 25, 400);
    QTextCharFormat format;
    format.setProperty(credits::kSizeProperty, percent);
    credits::setPixelSize(format, std::max(1, m_look.basePixelSize * percent / 100));
    mergeFormat(start, end, format);
}

void CreditsEditor::setColor(int start, int end, const QString& color)
{
    QTextCharFormat format;
    const bool own = QColor::isValidColorName(color) && color.size() == 7;
    format.setProperty(credits::kColorProperty, own ? color.toLower() : QString());
    format.setForeground(own ? QColor(color) : m_look.color);
    mergeFormat(start, end, format);
}

void CreditsEditor::setAlign(int start, int end, const QString& align)
{
    QTextDocument* doc = textDocument();
    if (!doc) {
        return;
    }
    QTextCursor cursor = rangeCursor(start, start == end ? start : end);
    if (start == end) {
        cursor.clearSelection();
    }
    QTextBlockFormat format;
    format.setAlignment(align == QStringLiteral("left")    ? Qt::AlignLeft
                        : align == QStringLiteral("right") ? Qt::AlignRight
                                                           : Qt::AlignHCenter);
    cursor.mergeBlockFormat(format);
}

int CreditsEditor::setType(int start, int end, const QString& type)
{
    QTextDocument* doc = textDocument();
    if (!doc) {
        return start;
    }
    const int last = doc->characterCount() - 1;
    QTextBlock first = doc->findBlock(std::clamp(std::min(start, end), 0, last));
    const QTextBlock final = doc->findBlock(std::clamp(std::max(start, end), 0, last));
    int cursorAt = std::clamp(end, 0, last);
    QTextCursor cursor(doc);
    cursor.beginEditBlock();
    for (QTextBlock block = first; block.isValid(); block = block.next()) {
        const QString before = block.blockFormat().property(credits::kTypeProperty).toString();
        QTextBlockFormat format;
        format.setProperty(credits::kTypeProperty, type);
        cursor.setPosition(block.position());
        cursor.mergeBlockFormat(format);
        // The whole line, for its text's look.
        QTextCursor line(block);
        line.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        if (type == QStringLiteral("heading") && before != type) {
            QTextCharFormat look;
            look.setFontWeight(QFont::Bold);
            look.setProperty(credits::kSizeProperty, 150);
            credits::setPixelSize(look, m_look.basePixelSize * 3 / 2);
            line.mergeCharFormat(look);
            line.mergeBlockCharFormat(look);
        } else if (before == QStringLiteral("heading") && type != before) {
            QTextCharFormat look;
            look.setFontWeight(QFont::Normal);
            look.setProperty(credits::kSizeProperty, 100);
            credits::setPixelSize(look, m_look.basePixelSize);
            line.mergeCharFormat(look);
            line.mergeBlockCharFormat(look);
        }
        if (type == QStringLiteral("pair") && !block.text().contains(u'\t')) {
            QTextCursor endOfLine(block);
            endOfLine.movePosition(QTextCursor::EndOfBlock);
            endOfLine.insertText(QStringLiteral("\t"));
            if (block == first) {
                cursorAt = endOfLine.position();
            }
        }
        if (block == final) {
            break;
        }
    }
    cursor.endEditBlock();
    return cursorAt;
}

int CreditsEditor::newLine(int position)
{
    QTextDocument* doc = textDocument();
    if (!doc) {
        return position;
    }
    QTextCursor cursor(doc);
    cursor.setPosition(std::clamp(position, 0, doc->characterCount() - 1));
    const QTextBlockFormat current = cursor.blockFormat();
    if (current.property(credits::kTypeProperty).toString() == QStringLiteral("heading") && cursor.atBlockEnd()) {
        QTextBlockFormat line = current;
        line.setProperty(credits::kTypeProperty, QStringLiteral("line"));
        QTextCharFormat plain;
        plain.setProperty(credits::kSizeProperty, 100);
        credits::setPixelSize(plain, m_look.basePixelSize);
        plain.setForeground(m_look.color);
        cursor.insertBlock(line, plain);
    } else {
        cursor.insertBlock();
    }
    return cursor.position();
}

void CreditsEditor::onContentsChange()
{
    if (m_quiet) {
        return;
    }
    emit edited();
    // A paste may bring fonts and colours from elsewhere: tidied once the edit is over.
    if (!m_tidyQueued) {
        m_tidyQueued = true;
        QTimer::singleShot(0, this, [this]() {
            m_tidyQueued = false;
            tidy();
        });
    }
}

void CreditsEditor::tidy()
{
    QTextDocument* doc = textDocument();
    if (!doc) {
        return;
    }
    m_quiet = true;
    credits::normalize(*doc, m_look);
    m_quiet = false;
}

} // namespace fusion::ui
