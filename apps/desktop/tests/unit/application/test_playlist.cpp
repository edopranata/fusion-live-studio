#include "application/input_definition.h"
#include "application/playlist.h"

#include <QJsonArray>
#include <QJsonObject>

#include <gtest/gtest.h>

#include <set>

using namespace fusion;
using application::InputDefinition;
using application::InputType;
using application::PlaylistCursor;
namespace keys = application::playlist_settings;

namespace {

InputDefinition playlist(const QStringList& files, QJsonObject options = {})
{
    QJsonArray tracks;
    for (const QString& file : files) {
        tracks.append(QJsonObject{{QLatin1String(keys::kTrackFile), file}});
    }
    options.insert(QLatin1String(keys::kTracks), tracks);
    return application::makeInputDefinition(InputType::Playlist, QStringLiteral("Music"), options);
}

const QStringList kFiles{QStringLiteral("/m/a.mp3"), QStringLiteral("/m/b.wav"), QStringLiteral("/m/c.flac")};

} // namespace

TEST(Playlist, IsASoundClipThatDoesNotFollowProgram)
{
    const InputDefinition input = playlist(kFiles);
    EXPECT_EQ(application::inputTypeName(InputType::Playlist), QStringLiteral("playlist"));
    EXPECT_EQ(application::inputTypeFromName(QStringLiteral("playlist")), InputType::Playlist);
    EXPECT_TRUE(application::hasAudio(input));
    EXPECT_TRUE(application::hasVideo(input)); // a picture made from the sound
    EXPECT_TRUE(application::hasPlayback(input));
    EXPECT_TRUE(application::playsFile(input));
    EXPECT_TRUE(application::loops(input));
    EXPECT_FALSE(input.audio.followsVideo) << "a backsound";
    EXPECT_FALSE(application::canRecordIso(input));
    EXPECT_TRUE(application::validateInputDefinition(input));
}

TEST(Playlist, NeedsAtLeastOneFile)
{
    EXPECT_FALSE(application::validateInputDefinition(playlist({})));
    EXPECT_FALSE(application::validateInputDefinition(playlist({QStringLiteral(" ")})));
}

TEST(Playlist, TracksAndOptions)
{
    const InputDefinition input = playlist({QStringLiteral("/m/a.mp3"), QString(), QStringLiteral("/m/b.wav")},
                                           {{QLatin1String(keys::kShuffle), true}});
    EXPECT_EQ(application::playlistTracks(input), (QStringList{QStringLiteral("/m/a.mp3"), QStringLiteral("/m/b.wav")}));
    EXPECT_TRUE(application::playlistShuffles(input));
    EXPECT_FALSE(application::playlistShuffles(playlist(kFiles)));
    EXPECT_EQ(application::trackTitle(QStringLiteral("/m/Song 1.final.mp3")), QStringLiteral("Song 1.final"));
}

TEST(PlaylistCursor, PlaysInOrderAndStopsAtTheEndWithoutLoop)
{
    PlaylistCursor cursor(kFiles, false, false, 1);
    EXPECT_EQ(cursor.count(), 3);
    EXPECT_EQ(cursor.current(), kFiles[0]);
    EXPECT_TRUE(cursor.advance());
    EXPECT_TRUE(cursor.advance());
    EXPECT_EQ(cursor.current(), kFiles[2]);
    EXPECT_FALSE(cursor.advance());
    EXPECT_EQ(cursor.position(), 2);
}

TEST(PlaylistCursor, LoopStartsAgainAtTheFirstFile)
{
    PlaylistCursor cursor(kFiles, false, true, 1);
    cursor.goTo(2);
    EXPECT_TRUE(cursor.advance());
    EXPECT_EQ(cursor.position(), 0);
    EXPECT_EQ(cursor.current(), kFiles[0]);
}

TEST(PlaylistCursor, ShufflePlaysEveryFileOnceARoundAndNotTwiceInARow)
{
    QStringList many;
    for (int i = 0; i < 8; ++i) {
        many.append(QStringLiteral("/m/%1.mp3").arg(i));
    }
    PlaylistCursor cursor(many, true, true, 42);
    QString previous;
    for (int round = 0; round < 20; ++round) {
        std::set<QString> heard;
        for (int i = 0; i < cursor.count(); ++i) {
            EXPECT_NE(cursor.current(), previous) << "round " << round;
            heard.insert(cursor.current());
            previous = cursor.current();
            ASSERT_TRUE(cursor.advance());
        }
        EXPECT_EQ(heard.size(), 8u);
    }
    // The same seed gives the same order.
    EXPECT_EQ(PlaylistCursor(many, true, true, 7), PlaylistCursor(many, true, true, 7));
}

TEST(PlaylistCursor, StepGoesAroundTheEndsOnlyWithLoop)
{
    PlaylistCursor once(kFiles, false, false, 1);
    EXPECT_FALSE(once.step(-1));
    EXPECT_TRUE(once.step(1));
    EXPECT_EQ(once.position(), 1);
    once.goTo(2);
    EXPECT_FALSE(once.step(1));

    PlaylistCursor looping(kFiles, false, true, 1);
    EXPECT_TRUE(looping.step(-1));
    EXPECT_EQ(looping.position(), 2);
    EXPECT_TRUE(looping.step(1));
    EXPECT_EQ(looping.position(), 0);
    looping.goTo(99);
    EXPECT_EQ(looping.position(), 2);
}

TEST(PlaylistCursor, ChangedListKeepsTheFilePlayingWhenItIsStillThere)
{
    PlaylistCursor cursor(kFiles, false, true, 1);
    cursor.goTo(1); // b
    EXPECT_TRUE(cursor.update({kFiles[2], kFiles[1]}, false, true));
    EXPECT_EQ(cursor.current(), kFiles[1]);
    EXPECT_EQ(cursor.position(), 1);
    EXPECT_EQ(cursor.count(), 2);

    EXPECT_FALSE(cursor.update({kFiles[0], kFiles[2]}, false, false)) << "b removed";
    EXPECT_EQ(cursor.position(), 0);
    EXPECT_FALSE(cursor.loops());
}

TEST(SoundPicture, NamesAndDefault)
{
    for (const auto picture : application::soundPictures()) {
        EXPECT_EQ(application::soundPictureFromName(application::soundPictureName(picture)), picture);
    }
    EXPECT_EQ(application::soundPictures().size(), 7U);
    EXPECT_FALSE(application::soundPictureFromName(QStringLiteral("spiral")).has_value());

    InputDefinition music = playlist({QStringLiteral("/music/a.mp3")});
    EXPECT_TRUE(application::showsSoundPicture(music));
    EXPECT_EQ(application::soundPicture(music), application::SoundPicture::LedBars);
    music.settings.insert(QLatin1String(application::input_settings::kSoundPicture), QStringLiteral("circle"));
    EXPECT_EQ(application::soundPicture(music), application::SoundPicture::Circle);
    music.settings.insert(QLatin1String(application::input_settings::kSoundPicture), QStringLiteral("spiral"));
    EXPECT_EQ(application::soundPicture(music), application::SoundPicture::LedBars) << "unknown: the default";
}

TEST(SoundPicture, OnlySoundGetsAPicture)
{
    InputDefinition clip = application::makeInputDefinition(InputType::VideoFile, QStringLiteral("Clip"));
    clip.settings.insert(QLatin1String(application::input_settings::kFilePath), QStringLiteral("/music/song.mp3"));
    EXPECT_TRUE(application::showsSoundPicture(clip));
    clip.settings.insert(QLatin1String(application::input_settings::kFilePath), QStringLiteral("/clips/intro.mp4"));
    EXPECT_FALSE(application::showsSoundPicture(clip));
    EXPECT_FALSE(application::showsSoundPicture(
        application::makeInputDefinition(InputType::Slideshow, QStringLiteral("Slides"))));
}
