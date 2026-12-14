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
