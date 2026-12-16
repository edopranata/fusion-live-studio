#include "credits_document.h"

#include "application/text_input.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTextCursor>
#include <QTextDocument>

#include <gtest/gtest.h>

using namespace fusion;
namespace credits = ui::credits;

namespace {

QJsonObject run(const QString& text, QJsonObject options = {})
{
    options.insert(QStringLiteral("text"), text);
    return options;
}

QJsonObject block(const QString& type, const QString& align, QJsonArray runs, QJsonArray runs2 = {})
{
    QJsonObject b{{QStringLiteral("type"), type}, {QStringLiteral("align"), align}, {QStringLiteral("runs"), runs}};
    if (type == QStringLiteral("pair")) {
        b.insert(QStringLiteral("runs2"), runs2);
    }
    return b;
}

} // namespace

// Readable failures.
QT_BEGIN_NAMESPACE
inline void PrintTo(const QJsonArray& value, std::ostream* out)
{
    *out << QJsonDocument(value).toJson(QJsonDocument::Compact).toStdString();
}
QT_END_NAMESPACE

TEST(CreditsDocument, BlocksComeBackAsTheyWere)
{
    const QJsonArray stored = application::creditsBlocks(QJsonArray{
        block(QStringLiteral("heading"), QStringLiteral("center"),
              {run(QStringLiteral("Thank you"), {{QStringLiteral("bold"), true}, {QStringLiteral("size"), 150}})}),
        block(QStringLiteral("line"), QStringLiteral("left"), {}),
        block(QStringLiteral("pair"), QStringLiteral("left"), {run(QStringLiteral("Director"))},
              {run(QStringLiteral("Ana ")), run(QStringLiteral("Putri"), {{QStringLiteral("italic"), true},
                                                                         {QStringLiteral("color"), QStringLiteral("#ffcc00")}})}),
        block(QStringLiteral("line"), QStringLiteral("right"),
              {run(QStringLiteral("and "), {{QStringLiteral("underline"), true}}), run(QStringLiteral("everyone"), {{QStringLiteral("size"), 80}})}),
    });
    QTextDocument document;
    credits::load(document, stored, {});
    EXPECT_EQ(document.blockCount(), 4);
    EXPECT_EQ(credits::blocks(document), stored);
    EXPECT_FALSE(credits::normalize(document, {})) << "what load writes is already tidy";
}

TEST(CreditsDocument, PairsSplitAtTheirFirstTab)
{
    QTextDocument document;
    credits::load(document, QJsonArray{block(QStringLiteral("pair"), QStringLiteral("center"), {run(QStringLiteral("Sound"))},
                                             {run(QStringLiteral("Budi"))})}, {});
    QTextCursor cursor(&document);
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(QStringLiteral("\tSantoso"));
    const QJsonObject pair = credits::blocks(document).at(0).toObject();
    EXPECT_EQ(pair.value(QStringLiteral("runs")).toArray(), (QJsonArray{run(QStringLiteral("Sound"))}));
    EXPECT_EQ(pair.value(QStringLiteral("runs2")).toArray(), (QJsonArray{run(QStringLiteral("Budi Santoso"))}));
}

TEST(CreditsDocument, PastedTextKeepsOnlyWhatCreditsHold)
{
    QTextDocument document;
    credits::load(document, {}, {});
    QTextCursor cursor(&document);
    cursor.insertHtml(QStringLiteral(
        "<p style=\"font-family:Times; font-size:30pt; color:#000000\"><b>Bold</b> <i>italic</i> "
        "<a href=\"https://example.com\">link</a><img src=\"x.png\"></p><p align=\"right\">two</p>"));
    EXPECT_TRUE(credits::normalize(document, {}));
    const QJsonArray blocks = application::creditsBlocks(credits::blocks(document));
    ASSERT_EQ(blocks.size(), 2);
    EXPECT_EQ(blocks[0].toObject().value(QStringLiteral("runs")).toArray(),
              (QJsonArray{run(QStringLiteral("Bold"), {{QStringLiteral("bold"), true}}), run(QStringLiteral(" ")),
                          run(QStringLiteral("italic"), {{QStringLiteral("italic"), true}}), run(QStringLiteral(" link"))}))
        << "no font, size, colour, link or picture";
    EXPECT_EQ(blocks[1].toObject().value(QStringLiteral("align")), QStringLiteral("right"));
    EXPECT_FALSE(credits::normalize(document, {})) << "tidy after one pass";
}
