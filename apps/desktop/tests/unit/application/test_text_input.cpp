#include "application/project.h"
#include "application/text_input.h"

#include <gtest/gtest.h>

using namespace fusion::application;
namespace t = text_settings;

namespace {

InputDefinition text(QJsonObject settings)
{
    return makeInputDefinition(InputType::Text, QStringLiteral("Text"), settings);
}

} // namespace

TEST(TextInput, EveryKindHasACompleteValidDefault)
{
    for (const QString& kind : textKinds()) {
        const QJsonObject defaults = defaultTextSettings(kind);
        const InputDefinition input = text(defaults);
        EXPECT_TRUE(validateInputDefinition(input)) << kind.toStdString();
        EXPECT_EQ(textSettings(input), defaults) << kind.toStdString() << ": defaults are within the limits";
        EXPECT_EQ(textSettings(text({{QLatin1String(t::kKind), kind}})), defaults);
    }
    EXPECT_EQ(inputTypeFromName(QStringLiteral("text")), InputType::Text);
    EXPECT_FALSE(validateInputDefinition(text({})));
    EXPECT_FALSE(validateInputDefinition(text({{QLatin1String(t::kKind), QStringLiteral("other")}})));
}

TEST(TextInput, InvalidOptionsFallBackAndNumbersAreClamped)
{
    const QJsonObject s = textSettings(text({
        {QLatin1String(t::kKind), QStringLiteral("countdown")},
        {QLatin1String(t::kText), QStringLiteral("Mulai dalam")},
        {QLatin1String(t::kColor), QStringLiteral("red;}")},
        {QLatin1String(t::kBackColor), QStringLiteral("#00FF7f")},
        {QLatin1String(t::kSize), 100000},
        {QLatin1String(t::kDuration), -4},
        {QLatin1String(t::kTargetTime), QStringLiteral("25:00")},
        {QLatin1String(t::kPosition), QStringLiteral("outside")},
        {QLatin1String(t::kBold), QStringLiteral("yes")},
    }));
    const auto value = [&s](const char* name) { return s.value(QLatin1String(name)); };
    EXPECT_EQ(value(t::kText), QStringLiteral("Mulai dalam"));
    EXPECT_EQ(value(t::kColor), QStringLiteral("#ffffff"));
    EXPECT_EQ(value(t::kBackColor), QStringLiteral("#00FF7f"));
    EXPECT_EQ(value(t::kSize), 600);
    EXPECT_EQ(value(t::kDuration), 1);
    EXPECT_EQ(value(t::kTargetTime), QStringLiteral("09:00"));
    EXPECT_EQ(value(t::kPosition), QStringLiteral("middle-center"));
    EXPECT_EQ(value(t::kBold), true);
}

TEST(TextInput, OwnPositionKeepsItsPlace)
{
    const QJsonObject s = textSettings(text({
        {QLatin1String(t::kKind), QStringLiteral("plain")},
        {QLatin1String(t::kPosition), QStringLiteral("custom")},
        {QLatin1String(t::kPosX), 2550},
        {QLatin1String(t::kPosY), 99999},
    }));
    EXPECT_EQ(s.value(QLatin1String(t::kPosition)), QStringLiteral("custom"));
    EXPECT_EQ(s.value(QLatin1String(t::kPosX)), 2550);
    EXPECT_EQ(s.value(QLatin1String(t::kPosY)), 10000);
}

TEST(TextInput, IsATransparentVideoInputAtTheProjectSize)
{
    const InputDefinition input = text(defaultTextSettings(QStringLiteral("ticker")));
    EXPECT_TRUE(hasVideo(input));
    EXPECT_TRUE(hasAlpha(input));
    EXPECT_FALSE(hasAudio(input));
    EXPECT_FALSE(hasPlayback(input));
    EXPECT_EQ(browserPageSize(input, {1280, 720, {30, 1}}), QSize(1280, 720));
}

TEST(TextInput, CreditsKeepOnlyTheirOwnFormat)
{
    const auto run = [](QJsonObject r) { return r; };
    const QJsonArray stored{
        QJsonObject{{QStringLiteral("type"), QStringLiteral("heading")}, {QStringLiteral("align"), QStringLiteral("left")},
                    {QStringLiteral("runs"), QJsonArray{run({{QStringLiteral("text"), QStringLiteral("Crew\n<b>x</b>")},
                                                            {QStringLiteral("bold"), true}, {QStringLiteral("italic"), false},
                                                            {QStringLiteral("size"), 9000}, {QStringLiteral("color"), QStringLiteral("#FF0000")},
                                                            {QStringLiteral("onclick"), QStringLiteral("alert(1)")}}),
                                                        run({{QStringLiteral("text"), QString()}})}}},
        QJsonObject{{QStringLiteral("type"), QStringLiteral("pair")}, {QStringLiteral("align"), QStringLiteral("middle")},
                    {QStringLiteral("runs"), QJsonArray{run({{QStringLiteral("text"), QStringLiteral("Camera")},
                                                            {QStringLiteral("color"), QStringLiteral("red;}")}})}},
                    {QStringLiteral("runs2"), QJsonArray{run({{QStringLiteral("text"), QStringLiteral("Ana")}})}}},
        QJsonObject{{QStringLiteral("type"), QStringLiteral("script")}},
        QStringLiteral("not a block"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("line")}},
    };
    const QJsonArray blocks = creditsBlocks(stored);
    ASSERT_EQ(blocks.size(), 3);
    const QJsonObject heading = blocks[0].toObject();
    EXPECT_EQ(heading.value(QStringLiteral("align")), QStringLiteral("left"));
    const QJsonArray runs = heading.value(QStringLiteral("runs")).toArray();
    ASSERT_EQ(runs.size(), 1) << "empty runs are left out";
    EXPECT_EQ(runs[0].toObject(), (QJsonObject{{QStringLiteral("text"), QStringLiteral("Crew <b>x</b>")}, {QStringLiteral("bold"), true},
                                               {QStringLiteral("size"), 400}, {QStringLiteral("color"), QStringLiteral("#ff0000")}}));
    const QJsonObject pair = blocks[1].toObject();
    EXPECT_EQ(pair.value(QStringLiteral("align")), QStringLiteral("center"));
    EXPECT_EQ(pair.value(QStringLiteral("runs")).toArray()[0].toObject(), (QJsonObject{{QStringLiteral("text"), QStringLiteral("Camera")}}));
    EXPECT_EQ(pair.value(QStringLiteral("runs2")).toArray().size(), 1);
    EXPECT_EQ(blocks[2].toObject(), (QJsonObject{{QStringLiteral("type"), QStringLiteral("line")}, {QStringLiteral("align"), QStringLiteral("center")},
                                                 {QStringLiteral("runs"), QJsonArray()}}));
    EXPECT_TRUE(creditsBlocks(QStringLiteral("text")).isEmpty());
}

TEST(TextInput, CreditsAreLimited)
{
    QJsonArray many;
    for (int i = 0; i < kMaxCreditsBlocks + 10; ++i) {
        many.append(QJsonObject{{QStringLiteral("type"), QStringLiteral("line")},
                                {QStringLiteral("runs"), QJsonArray{QJsonObject{{QStringLiteral("text"), QString(40, u'x')}}}}});
    }
    const QJsonArray blocks = creditsBlocks(many);
    EXPECT_LE(blocks.size(), kMaxCreditsBlocks);
    int length = 0;
    for (const QJsonValue& b : blocks) {
        for (const QJsonValue& r : b.toObject().value(QStringLiteral("runs")).toArray()) {
            length += static_cast<int>(r.toObject().value(QStringLiteral("text")).toString().size());
        }
    }
    EXPECT_EQ(length, kMaxCreditsLength);
}

TEST(TextInput, CreditsHaveATransportLikeAClip)
{
    const InputDefinition credits = text(defaultTextSettings(QStringLiteral("credits")));
    EXPECT_TRUE(isCredits(credits));
    EXPECT_TRUE(hasPlayback(credits));
    EXPECT_FALSE(playsFile(credits));
    EXPECT_TRUE(autoPlays(credits));
    EXPECT_TRUE(autoPauses(credits));
    EXPECT_FALSE(loops(credits));
    EXPECT_FALSE(hasPlayback(text(defaultTextSettings(QStringLiteral("ticker")))));
}
