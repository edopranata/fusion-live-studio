#pragma once

#include <QColor>
#include <QJsonArray>
#include <QTextFormat>

class QTextDocument;

// The credits editor's text (a QTextDocument shown in a QML TextArea) and the stored blocks
// of a credits input (application::creditsBlocks). Only what the blocks can hold stays in
// the editor: bold, italic, underline, a size and a colour per run, the alignment and the
// type of each line. A pasted text keeps bold, italic and underline; its fonts, sizes and
// colours are dropped (normalize).
//
// A "pair" line holds the role, a tab, then the name.
namespace fusion::ui::credits {

// Size in % of the input's text size (int), colour (#rrggbb, empty: the input's colour).
inline constexpr int kSizeProperty = QTextFormat::UserProperty + 1;
inline constexpr int kColorProperty = QTextFormat::UserProperty + 2;
// Line type: line, heading, pair (QString).
inline constexpr int kTypeProperty = QTextFormat::UserProperty + 3;

// How the editor shows the text: pixel size of 100 %, colour of runs without one, where the
// name of a pair line starts.
struct Look {
    int basePixelSize = 16;
    QColor color = Qt::white;
    qreal nameTab = 220;
};

// Sets only the pixel size of a character format.
void setPixelSize(QTextCharFormat& format, int pixels);

// Replaces the document's text by the blocks (already checked); no blocks: one empty line.
void load(QTextDocument& document, const QJsonArray& blocks, const Look& look);

// The document as blocks, in the stored form (to be checked by application::creditsBlocks).
[[nodiscard]] QJsonArray blocks(const QTextDocument& document);

// Brings every run and line to what the blocks can hold, shown with the look. Returns
// whether anything changed.
bool normalize(QTextDocument& document, const Look& look);

} // namespace fusion::ui::credits
