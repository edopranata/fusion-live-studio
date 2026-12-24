#pragma once

#include "credits_document.h"

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QQuickTextDocument>
#include <QVariantList>
#include <QVariantMap>

class QTextCursor;

namespace fusion::ui {

// Rich text editing of a credits input in a QML TextArea (WYSIWYG): bold, italic,
// underline, size, colour, alignment, section headings and "role — name" lines. The text
// is kept to what a credits input stores (credits_document.h); every change is announced
// by edited(), and blocks() gives it in the stored form.
//
// Positions are those of the TextArea (cursorPosition, selectionStart, selectionEnd). With
// nothing selected, a character format goes to the word at the position.
class CreditsEditor : public QObject {
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QQuickTextDocument* document READ document WRITE setDocument NOTIFY documentChanged)
    // Pixel size of 100 % in the editor, and the colour of text without its own.
    Q_PROPERTY(int basePixelSize READ basePixelSize WRITE setBasePixelSize NOTIFY lookChanged)
    Q_PROPERTY(QColor textColor READ textColor WRITE setTextColor NOTIFY lookChanged)

public:
    explicit CreditsEditor(QObject* parent = nullptr);

    [[nodiscard]] QQuickTextDocument* document() const { return m_document; }
    void setDocument(QQuickTextDocument* document);
    [[nodiscard]] int basePixelSize() const { return m_look.basePixelSize; }
    void setBasePixelSize(int size);
    [[nodiscard]] QColor textColor() const { return m_look.color; }
    void setTextColor(const QColor& color);

    // Shows stored blocks (application::textSettings' "credits").
    Q_INVOKABLE void load(const QVariantList& blocks);
    // The text as blocks, to be saved.
    [[nodiscard]] Q_INVOKABLE QVariantList blocks() const;

    // The format at a position (of the character before it; with a selection give its start
    // + 1): bold, italic, underline, size (%), color, align, type.
    [[nodiscard]] Q_INVOKABLE QVariantMap formatAt(int position) const;
    // what: bold, italic, underline. On unless every character of the range has it.
    Q_INVOKABLE void toggle(const QString& what, int start, int end);
    Q_INVOKABLE void setSize(int start, int end, int percent);
    // #rrggbb, or empty for the input's text colour.
    Q_INVOKABLE void setColor(int start, int end, const QString& color);
    // Of every line in the range: left, center, right.
    Q_INVOKABLE void setAlign(int start, int end, const QString& align);
    // Of every line in the range: line, heading, pair. A heading becomes bold at 150 %; a
    // pair line without a tab gets one at its end. Returns where the cursor goes.
    Q_INVOKABLE int setType(int start, int end, const QString& type);
    // Return pressed at a position: a new line after a heading is a normal one. Returns the
    // new cursor position.
    Q_INVOKABLE int newLine(int position);

signals:
    void documentChanged();
    void lookChanged();
    // The text or its format changed (not by load).
    void edited();

private:
    [[nodiscard]] QTextDocument* textDocument() const;
    // A cursor over the range, or over the word at start when it is empty.
    [[nodiscard]] QTextCursor rangeCursor(int start, int end) const;
    void mergeFormat(int start, int end, const QTextCharFormat& format);
    void onContentsChange();
    void tidy();

    QPointer<QQuickTextDocument> m_document;
    credits::Look m_look;
    bool m_quiet = false; // inside load or tidy
    bool m_tidyQueued = false;
};

} // namespace fusion::ui
