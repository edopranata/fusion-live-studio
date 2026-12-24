#include "application/input_definition.h"
#include "application/project_manager.h"
#include "application/text_input.h"
#include "storage/database.h"
#include "storage/migrations.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUrl>

#include <gtest/gtest.h>

using namespace fusion;
using application::InputDefinition;
using application::InputType;
using application::ProjectManager;
namespace keys = application::input_settings;

namespace {

application::ProjectSettings settings()
{
    application::ProjectSettings s;
    s.name = QStringLiteral("Show");
    return s;
}

InputDefinition videoFile(const QString& path)
{
    return application::makeInputDefinition(InputType::VideoFile, QStringLiteral("Clip"),
                                            QJsonObject{{QLatin1String(keys::kFilePath), path},
                                                        {QLatin1String(keys::kLoop), false}});
}

} // namespace

TEST(InputDefinition, TypeNamesRoundTrip)
{
    for (const InputType type :
         {InputType::TestPattern, InputType::Camera, InputType::VideoFile, InputType::Image}) {
        EXPECT_EQ(application::inputTypeFromName(application::inputTypeName(type)), type);
    }
    EXPECT_FALSE(application::inputTypeFromName(QStringLiteral("hologram")).has_value());
}

TEST(InputDefinition, Validation)
{
    EXPECT_TRUE(application::validateInputDefinition(
        application::makeInputDefinition(InputType::TestPattern, QStringLiteral("Bars"))));

    InputDefinition unnamed = application::makeInputDefinition(InputType::TestPattern, {});
    EXPECT_FALSE(application::validateInputDefinition(unnamed));

    EXPECT_FALSE(application::validateInputDefinition(
        application::makeInputDefinition(InputType::VideoFile, QStringLiteral("No path"))));
    EXPECT_FALSE(application::validateInputDefinition(
        application::makeInputDefinition(InputType::Camera, QStringLiteral("No device"))));
    EXPECT_TRUE(application::validateInputDefinition(application::makeInputDefinition(
        InputType::Camera, QStringLiteral("Cam"),
        QJsonObject{{QLatin1String(keys::kDeviceName), QStringLiteral("FaceTime HD")}})));

    InputDefinition noId = videoFile(QStringLiteral("/a.mp4"));
    noId.id = QUuid();
    EXPECT_FALSE(application::validateInputDefinition(noId));
}

TEST(InputsPersistence, InputsAreSavedAndReloadedInOrder)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("show.flsproj"));
    std::vector<InputDefinition> expected;
    {
        ProjectManager manager;
        ASSERT_TRUE(manager.createProject(path, settings()));
        auto bars = manager.addInput(
            application::makeInputDefinition(InputType::TestPattern, QStringLiteral("Bars")));
        ASSERT_TRUE(bars);
        auto clip = manager.addInput(videoFile(QStringLiteral("/media/clip.mp4")));
        ASSERT_TRUE(clip);
        InputDefinition disabled = application::makeInputDefinition(
            InputType::Image, QStringLiteral("Logo"),
            QJsonObject{{QLatin1String(keys::kFilePath), QStringLiteral("/media/logo.png")}});
        disabled.enabled = false;
        ASSERT_TRUE(manager.addInput(disabled));
        ASSERT_TRUE(manager.saveProject());
        expected = manager.currentProject()->inputs;
    }

    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path));
    EXPECT_EQ(reopened.currentProject()->inputs, expected);
}

TEST(InputsPersistence, RemovedInputsAreDeletedOnSave)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("show.flsproj"));
    {
        ProjectManager manager;
        ASSERT_TRUE(manager.createProject(path, settings()));
        auto first = manager.addInput(videoFile(QStringLiteral("/a.mp4")));
        auto second = manager.addInput(videoFile(QStringLiteral("/b.mp4")));
        ASSERT_TRUE(first && second);
        ASSERT_TRUE(manager.saveProject());
        ASSERT_TRUE(manager.removeInput(first.value().id));
        ASSERT_TRUE(manager.saveProject());
    }
    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path));
    ASSERT_EQ(reopened.currentProject()->inputs.size(), 1u);
    EXPECT_EQ(reopened.currentProject()->inputs.front().settings.value(QLatin1String(keys::kFilePath)),
              QStringLiteral("/b.mp4"));
}

TEST(InputsPersistence, InputChangesMarkProjectDirtyAndNotify)
{
    QTemporaryDir dir;
    ProjectManager manager;
    ASSERT_TRUE(manager.createProject(dir.filePath(QStringLiteral("show.flsproj")), settings()));
    QSignalSpy inputsChanged(&manager, &ProjectManager::inputsChanged);

    auto added = manager.addInput(videoFile(QStringLiteral("/a.mp4")));
    ASSERT_TRUE(added);
    EXPECT_TRUE(manager.isDirty());
    EXPECT_EQ(inputsChanged.count(), 1);

    InputDefinition renamed = added.value();
    renamed.name = QStringLiteral("  Renamed  ");
    ASSERT_TRUE(manager.updateInput(renamed));
    EXPECT_EQ(manager.findInput(renamed.id)->name, QStringLiteral("Renamed"));
    EXPECT_EQ(inputsChanged.count(), 2);

    // Unchanged update is a no-op.
    ASSERT_TRUE(manager.updateInput(*manager.findInput(renamed.id)));
    EXPECT_EQ(inputsChanged.count(), 2);

    EXPECT_FALSE(manager.updateInput(videoFile(QStringLiteral("/unknown.mp4"))));
    EXPECT_FALSE(manager.removeInput(QUuid::createUuid()));
    EXPECT_FALSE(manager.addInput(added.value())); // duplicate id
}

TEST(InputsPersistence, InvalidInputIsRejected)
{
    QTemporaryDir dir;
    ProjectManager manager;
    ASSERT_TRUE(manager.createProject(dir.filePath(QStringLiteral("show.flsproj")), settings()));
    auto result = manager.addInput(application::makeInputDefinition(InputType::VideoFile,
                                                                    QStringLiteral("No file")));
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, core::ErrorCode::InvalidArgument);
    EXPECT_TRUE(manager.currentProject()->inputs.empty());
}

TEST(InputsPersistence, ProjectFromSchemaVersionOneIsUpgraded)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("old.flsproj"));
    {
        auto db = storage::Database::open(path, storage::OpenMode::CreateNew);
        ASSERT_TRUE(db);
        auto migrations = storage::loadBuiltInMigrations();
        ASSERT_TRUE(migrations);
        std::vector<storage::Migration> onlyFirst{migrations.value().front()};
        ASSERT_TRUE(storage::applyMigrations(*db.value(), onlyFirst));
        ASSERT_TRUE(db.value()->exec(QStringLiteral(
            "INSERT INTO projects VALUES ('5b1c1f3e-8f7e-4a43-9a52-0c3f6f1d2a10', 'Old', 1920, "
            "1080, 30, 1, 48000, '2026-01-01T00:00:00.000Z', '2026-01-01T00:00:00.000Z')")));
    }

    ProjectManager manager;
    const auto opened = manager.openProject(path);
    ASSERT_TRUE(opened) << opened.error().toString().toStdString();
    EXPECT_TRUE(manager.currentProject()->inputs.empty());
    ASSERT_TRUE(manager.addInput(videoFile(QStringLiteral("/a.mp4"))));
    ASSERT_TRUE(manager.saveProject());

    auto db = storage::Database::open(path, storage::OpenMode::OpenExisting);
    ASSERT_TRUE(db);
    auto version = storage::currentSchemaVersion(*db.value());
    ASSERT_TRUE(version);
    EXPECT_EQ(version.value(), storage::loadBuiltInMigrations().value().back().version);
}

TEST(InputDefinitions, ReplayInputIsAClipWithAudioThatDoesNotLoop)
{
    const InputDefinition replay = application::makeInputDefinition(InputType::Replay, QStringLiteral("Replay"));
    EXPECT_TRUE(application::validateInputDefinition(replay));
    EXPECT_EQ(application::inputTypeName(InputType::Replay), QStringLiteral("replay"));
    EXPECT_EQ(application::inputTypeFromName(QStringLiteral("replay")), InputType::Replay);
    EXPECT_TRUE(application::hasPlayback(replay));
    EXPECT_TRUE(application::hasVideo(replay));
    EXPECT_TRUE(application::hasAudio(replay));
    EXPECT_FALSE(application::loops(replay));
    EXPECT_TRUE(application::autoPlays(replay));
    EXPECT_FALSE(application::canRecordIso(replay));
    EXPECT_EQ(application::replayBufferSeconds(replay), application::kDefaultReplayBufferSeconds);
    EXPECT_EQ(application::replaySeconds(replay), application::kDefaultReplaySeconds);

    InputDefinition extreme = replay;
    extreme.settings.insert(QLatin1String(keys::kBufferSeconds), 100000);
    extreme.settings.insert(QLatin1String(keys::kReplaySeconds), 0);
    EXPECT_EQ(application::replayBufferSeconds(extreme), application::kMaxReplayBufferSeconds);
    EXPECT_EQ(application::replaySeconds(extreme), application::kMinReplaySeconds);
}

TEST(InputDefinitions, IsoRecordingOnlyForVideoSourcesThatAskForIt)
{
    InputDefinition camera = application::makeInputDefinition(InputType::Camera, QStringLiteral("Cam"));
    EXPECT_TRUE(application::canRecordIso(camera));
    EXPECT_FALSE(application::recordsIso(camera));
    camera.settings.insert(QLatin1String(keys::kIsoRecord), true);
    EXPECT_TRUE(application::recordsIso(camera));
    camera.enabled = false;
    EXPECT_FALSE(application::recordsIso(camera));

    InputDefinition image = application::makeInputDefinition(InputType::Image, QStringLiteral("Logo"));
    image.settings.insert(QLatin1String(keys::kIsoRecord), true);
    EXPECT_FALSE(application::recordsIso(image));
    InputDefinition mic = application::makeInputDefinition(InputType::AudioDevice, QStringLiteral("Mic"));
    EXPECT_FALSE(application::canRecordIso(mic));
}

TEST(InputDefinitions, NdiInputNeedsASourceNameAndCarriesVideoAndAudio)
{
    EXPECT_EQ(application::inputTypeName(InputType::Ndi), QStringLiteral("ndi"));
    EXPECT_EQ(application::inputTypeFromName(QStringLiteral("ndi")), InputType::Ndi);

    EXPECT_FALSE(application::validateInputDefinition(
        application::makeInputDefinition(InputType::Ndi, QStringLiteral("No source"))));
    const InputDefinition ndi = application::makeInputDefinition(
        InputType::Ndi, QStringLiteral("Studio PC"),
        QJsonObject{{QLatin1String(keys::kNdiName), QStringLiteral("STUDIO-PC (OBS)")}});
    EXPECT_TRUE(application::validateInputDefinition(ndi));
    EXPECT_TRUE(application::hasVideo(ndi));
    EXPECT_TRUE(application::hasAudio(ndi));
    EXPECT_TRUE(ndi.audio.followsVideo);
    EXPECT_FALSE(application::hasPlayback(ndi));
    EXPECT_TRUE(application::canRecordIso(ndi));
}

TEST(InputsPersistence, NdiInputIsSavedAndReloaded)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("show.flsproj"));
    InputDefinition saved;
    {
        ProjectManager manager;
        ASSERT_TRUE(manager.createProject(path, settings()));
        auto added = manager.addInput(application::makeInputDefinition(
            InputType::Ndi, QStringLiteral("Studio PC"),
            QJsonObject{{QLatin1String(keys::kNdiName), QStringLiteral("STUDIO-PC (OBS)")}}));
        ASSERT_TRUE(added);
        ASSERT_TRUE(manager.saveProject());
        saved = manager.currentProject()->inputs.front();
    }
    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path));
    ASSERT_EQ(reopened.currentProject()->inputs.size(), 1u);
    EXPECT_EQ(reopened.currentProject()->inputs.front(), saved);
    EXPECT_EQ(reopened.currentProject()->inputs.front().type, InputType::Ndi);
}

TEST(InputDefinitions, SoundOnlyFilesAreAlwaysOnForABacksound)
{
    using application::isAudioFile;
    EXPECT_TRUE(isAudioFile(QStringLiteral("/music/Intro.MP3")));
    EXPECT_TRUE(isAudioFile(QStringLiteral("C:\\music\\bed.wav")));
    EXPECT_TRUE(isAudioFile(QStringLiteral("song.m4a")));
    EXPECT_FALSE(isAudioFile(QStringLiteral("clip.mp4")));
    EXPECT_FALSE(isAudioFile(QStringLiteral("mp3")));
    EXPECT_FALSE(isAudioFile(QString()));

    const auto music = application::makeInputDefinition(
        application::InputType::VideoFile, QStringLiteral("Music"),
        QJsonObject{{QLatin1String(application::input_settings::kFilePath), QStringLiteral("/music/bed.mp3")}});
    EXPECT_FALSE(music.audio.followsVideo) << "heard without being on Program";
    EXPECT_TRUE(application::hasAudio(music));
    const auto clip = application::makeInputDefinition(
        application::InputType::VideoFile, QStringLiteral("Clip"),
        QJsonObject{{QLatin1String(application::input_settings::kFilePath), QStringLiteral("/clips/a.mp4")}});
    EXPECT_TRUE(clip.audio.followsVideo);
}

TEST(InputDefinitions, WindowInputNamesAnApplicationAndAWindow)
{
    namespace k = application::input_settings;
    const auto window = [](QJsonObject settings) {
        return application::makeInputDefinition(application::InputType::Window, QStringLiteral("Meeting"), settings);
    };
    const QJsonObject good{{QLatin1String(k::kWindowApp), QStringLiteral("com.example.meet")},
                           {QLatin1String(k::kWindowTitle), QStringLiteral("Meeting join | Monday")}};
    EXPECT_EQ(application::inputTypeFromName(QStringLiteral("window")), application::InputType::Window);
    EXPECT_TRUE(application::validateInputDefinition(window(good)));
    for (const char* key : {k::kWindowApp, k::kWindowTitle}) {
        QJsonObject missing = good;
        missing.remove(QLatin1String(key));
        EXPECT_FALSE(application::validateInputDefinition(window(missing))) << key;
    }
    EXPECT_TRUE(application::hasVideo(window(good)));
    EXPECT_TRUE(application::hasAudio(window(good)));
    EXPECT_TRUE(application::canRecordIso(window(good)));
    QJsonObject mute = good;
    mute.insert(QLatin1String(k::kWindowAudio), false);
    EXPECT_FALSE(application::hasAudio(window(mute)));
}

TEST(InputDefinitions, WindowTitleMatchesTheSameKindOfWindowOnly)
{
    const QString chosen = QStringLiteral("Meeting join | Meeting with Ann | Microsoft Teams");
    const auto matches = [&](const char* title) {
        return application::matchesWindowTitle(chosen, QString::fromLatin1(title));
    };
    EXPECT_TRUE(matches("Meeting join | Meeting with Ann | Microsoft Teams"));
    EXPECT_TRUE(matches("Meeting join | Weekly | Microsoft Teams"));
    EXPECT_FALSE(matches("Chat | Ann | Microsoft Teams"));
    EXPECT_FALSE(matches("Meeting join"));
    EXPECT_FALSE(matches(""));
    EXPECT_FALSE(application::matchesWindowTitle(QStringLiteral("Slides"), QStringLiteral("Slides | Other")));
    EXPECT_FALSE(application::matchesWindowTitle({}, {}));
}

TEST(InputDefinitions, BrowserInputNeedsAWebOrFileAddress)
{
    namespace k = application::input_settings;
    const auto browser = [](const QString& url, QJsonObject settings = {}) {
        settings.insert(QLatin1String(k::kUrl), url);
        return application::makeInputDefinition(application::InputType::Browser, QStringLiteral("Page"), settings);
    };
    const QString good = QStringLiteral("https://example.com/overlay?token=s3cret");
    EXPECT_EQ(application::inputTypeFromName(QStringLiteral("browser")), application::InputType::Browser);
    EXPECT_TRUE(application::validateInputDefinition(browser(good)));
    EXPECT_TRUE(application::validateInputDefinition(browser(QStringLiteral("file:///pages/score.html"))));
    for (const char* bad : {"", "example.com", "ftp://example.com/a", "javascript:alert(1)", "https://",
                            "https://user:pw@example.com/"}) {
        EXPECT_FALSE(application::validateInputDefinition(browser(QLatin1String(bad)))) << bad;
    }
    EXPECT_FALSE(application::validateInputDefinition(browser(good, {{QLatin1String(k::kPageWidth), 5}})));
    EXPECT_FALSE(application::validateInputDefinition(browser(good, {{QLatin1String(k::kPageHeight), 5000}})));
    EXPECT_FALSE(application::validateInputDefinition(browser(good, {{QLatin1String(k::kPageFps), 0}})));

    // Defaults: project size, 30 fps, with its own background; video only.
    const auto page = browser(good);
    EXPECT_EQ(application::browserPageSize(page, {1280, 720, {30, 1}}), QSize(1280, 720));
    EXPECT_EQ(application::browserFps(page), 30);
    EXPECT_FALSE(application::hasAlpha(page)) << "a web page looks as in a browser";
    EXPECT_TRUE(application::hasAlpha(browser(good, {{QLatin1String(k::kTransparent), true}})));
    EXPECT_TRUE(application::hasVideo(page));
    EXPECT_FALSE(application::hasAudio(page));
    EXPECT_EQ(application::browserUrlForLog(good), QStringLiteral("https://example.com/…"));
}

TEST(InputFiles, ExtensionTellsTheKindOfInput)
{
    const auto kind = [](const char* path) { return application::inputTypeForFile(QString::fromUtf8(path)); };
    EXPECT_EQ(kind("/a/Clip.One.MP4"), InputType::VideoFile);
    EXPECT_EQ(kind("/a/song.mp3"), InputType::VideoFile); // a clip with sound only
    EXPECT_EQ(kind("/a/Photo.JPG"), InputType::Image);
    EXPECT_EQ(kind("/a/Slides.PDF"), InputType::Document);
    EXPECT_EQ(kind("/a/Slides.PPTX"), InputType::Document);
    EXPECT_TRUE(application::isPresentationFile(QStringLiteral("/a/Slides.PPTX")));
    EXPECT_FALSE(application::isPresentationFile(QStringLiteral("/a/pptx.pdf")));
    EXPECT_FALSE(kind("/a/notes.txt"));
    EXPECT_FALSE(kind("/a/no extension"));
    EXPECT_FALSE(kind("/a.mp4/folder"));
    EXPECT_FALSE(kind(""));
}

TEST(DocumentInput, PageIsKeptFromOne)
{
    InputDefinition input = application::makeInputDefinition(InputType::Document, QStringLiteral("Slides"));
    EXPECT_FALSE(application::validateInputDefinition(input)) << "needs a file";
    input.settings.insert(QLatin1String(keys::kFilePath), QStringLiteral("/a/slides.pdf"));
    EXPECT_TRUE(application::validateInputDefinition(input));
    EXPECT_EQ(application::inputTypeFromName(application::inputTypeName(InputType::Document)), InputType::Document);
    EXPECT_EQ(application::documentPage(input), 1);
    input.settings.insert(QLatin1String(keys::kPage), 7);
    EXPECT_EQ(application::documentPage(input), 7);
    input.settings.insert(QLatin1String(keys::kPage), -2);
    EXPECT_EQ(application::documentPage(input), 1);
    EXPECT_FALSE(application::hasAudio(input));
    EXPECT_TRUE(application::hasVideo(input));
}

TEST(DocumentInput, PageKeyKeepsAnyPath)
{
    const QString path = QStringLiteral("/Users/é/Rapat #1 100%/a?b.pdf");
    const QString key = application::documentPageKey(path, 12);
    EXPECT_EQ(QUrl(QStringLiteral("image://document/") + key).path(), u'/' + key) << "nothing to escape";
    EXPECT_EQ(application::documentPageFromKey(key), std::make_pair(path, 12));
    for (const char* bad : {"", "12", "/abc", "x/YQ", "0/YQ", "3/"}) {
        EXPECT_EQ(application::documentPageFromKey(QString::fromLatin1(bad)).second, 0) << bad;
    }
}

// A project made with a newer version (e.g. a credits input opened in 0.2.0, which reported
// the whole project as damaged): it opens; the unknown text kind is kept through a save.
TEST(InputsPersistence, TextKindOfANewerVersionIsKeptAndTheProjectOpens)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("newer.flsproj"));
    {
        ProjectManager manager;
        ASSERT_TRUE(manager.createProject(path, settings()));
        ASSERT_TRUE(manager.addInput(application::makeInputDefinition(InputType::TestPattern, QStringLiteral("Bars"))));
        ASSERT_TRUE(manager.addInput(application::makeInputDefinition(
            InputType::Text, QStringLiteral("Ticker"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("ticker")}})));
        ASSERT_TRUE(manager.saveProject());
    }
    {
        // What a newer version wrote: a kind this one does not know.
        auto db = storage::Database::open(path, storage::OpenMode::OpenExisting);
        ASSERT_TRUE(db);
        ASSERT_TRUE(db.value()->exec(QStringLiteral(
            "UPDATE inputs SET settings = '{\"kind\":\"future_kind\",\"lines\":[1,2,3]}' WHERE name = 'Ticker'")));
    }

    ProjectManager manager;
    const auto opened = manager.openProject(path);
    ASSERT_TRUE(opened) << opened.error().toString().toStdString();
    ASSERT_EQ(manager.currentProject()->inputs.size(), 2u);
    InputDefinition text = manager.currentProject()->inputs.at(1);
    EXPECT_TRUE(application::isTextFromNewerVersion(text));
    text.name = QStringLiteral("Closing");
    EXPECT_TRUE(manager.updateInput(text)) << "it can be renamed";
    InputDefinition other = text;
    other.settings.insert(QStringLiteral("lines"), QJsonArray());
    EXPECT_FALSE(manager.updateInput(other)) << "its settings cannot be changed here";
    ASSERT_TRUE(manager.saveProject());

    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path));
    const InputDefinition& kept = reopened.currentProject()->inputs.at(1);
    EXPECT_EQ(kept.name, QStringLiteral("Closing"));
    EXPECT_EQ(kept.settings.value(QStringLiteral("kind")).toString(), QStringLiteral("future_kind"));
    EXPECT_EQ(kept.settings.value(QStringLiteral("lines")).toArray().size(), 3) << "its settings are not lost";
}

TEST(InputsPersistence, InputTypeOfANewerVersionSaysSo)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("newer.flsproj"));
    {
        ProjectManager manager;
        ASSERT_TRUE(manager.createProject(path, settings()));
        ASSERT_TRUE(manager.addInput(application::makeInputDefinition(InputType::TestPattern, QStringLiteral("Bars"))));
        ASSERT_TRUE(manager.saveProject());
    }
    {
        auto db = storage::Database::open(path, storage::OpenMode::OpenExisting);
        ASSERT_TRUE(db);
        ASSERT_TRUE(db.value()->exec(QStringLiteral("UPDATE inputs SET type = 'hologram'")));
    }
    ProjectManager manager;
    const auto opened = manager.openProject(path);
    ASSERT_FALSE(opened);
    EXPECT_TRUE(opened.error().recoverySuggestion.contains(QStringLiteral("newer version")))
        << opened.error().toString().toStdString();
}
