#include "application/audio_settings.h"
#include "application/input_definition.h"

#include <QJsonObject>

#include <gtest/gtest.h>

using namespace fusion;
using application::AudioBus;
using application::InputType;
namespace keys = application::input_settings;

TEST(Visualizer, ShowsABusWithoutSoundOfItsOwn)
{
    EXPECT_EQ(application::inputTypeName(InputType::Visualizer), QStringLiteral("visualizer"));
    EXPECT_EQ(application::inputTypeFromName(QStringLiteral("visualizer")), InputType::Visualizer);

    auto input = application::makeInputDefinition(InputType::Visualizer, QStringLiteral("Spectrum"));
    EXPECT_TRUE(static_cast<bool>(application::validateInputDefinition(input))) << "needs no settings";
    EXPECT_FALSE(application::hasAudio(input)) << "its sound would come back into the mix";
    EXPECT_TRUE(application::hasVideo(input));
    EXPECT_FALSE(application::hasPlayback(input));
    EXPECT_TRUE(application::showsSoundPicture(input));
    EXPECT_EQ(application::visualizerBus(input), AudioBus::Master);
    EXPECT_FALSE(application::hasAlpha(input));

    input.settings.insert(QLatin1String(keys::kAudioBus), application::audioBusName(AudioBus::B));
    input.settings.insert(QLatin1String(keys::kTransparent), true);
    EXPECT_EQ(application::visualizerBus(input), AudioBus::B);
    EXPECT_TRUE(application::hasAlpha(input));

    input.settings.insert(QLatin1String(keys::kAudioBus), QStringLiteral("bus_z"));
    EXPECT_EQ(application::visualizerBus(input), AudioBus::Master) << "unknown: Master";
}
