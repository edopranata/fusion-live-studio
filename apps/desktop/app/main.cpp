#if defined(FUSION_HAS_PDF)
#include "document/document_renderer.h"
#include "document/document_thumbnails.h"
#include "document/presentation_converter.h"
#if defined(FUSION_HAS_WEBENGINE)
#include "document/open_fonts.h"
#include "document/web_slide_program.h"
#endif
#endif
#if defined(FUSION_HAS_WEBENGINE)
#include "browser/web_page_renderer.h"
#endif
#include "application/project_manager.h"
#include "application/project_recovery.h"
#include "audio/audio_mixer.h"
#include "capture/screen_capture_kit.h"
#if defined(Q_OS_WIN)
#include "capture/windows_capture.h"
#endif
#include "core/app_settings.h"
#include "core/build_info.h"
#include "core/logging.h"
#include "core/resource_monitor.h"
#include "core/shutdown_watchdog.h"
#include "core/secret_store.h"
#include "guest/guest_server.h"
#include "guest/self_signed_certificate.h"
#include "gstreamer/asio_devices.h"
#include "gstreamer/device_monitor.h"
#include "gstreamer/gst_audio_engine.h"
#include "gstreamer/gst_input_source_factory.h"
#include "gstreamer/gst_output_sink.h"
#include "gstreamer/gst_program_output.h"
#include "gstreamer/gst_remuxer.h"
#include "gstreamer/gst_runtime.h"
#include "gstreamer/gst_scene_source.h"
#include "gstreamer/virtual_camera.h"
#include "inputs/input_manager.h"
#include "playback/playback_director.h"
#include "ptz/onvif_ptz_adapter.h"
#include "ptz/ptz_manager.h"
#include "recording/recording_manager.h"
#include "replay/replay_manager.h"
#include "scenes/scene_manager.h"
#include "slideshow/slide_thumbnails.h"
#include "slideshow/slideshow_renderer.h"
#include "streaming/ndi_output.h"
#include "streaming/streaming_manager.h"
#include "switcher/switcher.h"
#include "endurance_driver.h"
#include "single_instance.h"
#include "fusion_build_info.h"
#include "health_logger.h"
#include "icon_provider.h"
#include "viewmodels/audio_mixer_model.h"
#include "viewmodels/display_output_model.h"
#include "power/display_sleep_inhibitor.h"
#include "power/process_speed.h"
#include "viewmodels/input_list_model.h"
#include "viewmodels/app_settings_model.h"
#include "viewmodels/clock_model.h"
#include "viewmodels/snapshot_model.h"
#include "viewmodels/storage_model.h"
#include "viewmodels/asio_channels_model.h"
#include "viewmodels/midi_model.h"
#include "midi/midi_controller.h"
#include "midi/system_midi_input.h"
#include "viewmodels/document_control_model.h"
#include "viewmodels/page_keys_model.h"
#include "viewmodels/ndi_output_model.h"
#include "viewmodels/virtual_camera_model.h"
#include "viewmodels/output_view_model.h"
#include "viewmodels/preflight_model.h"
#include "viewmodels/picture_editor_model.h"
#include "viewmodels/playback_control_model.h"
#include "viewmodels/project_view_model.h"
#include "viewmodels/ptz_view_model.h"
#include "viewmodels/replay_view_model.h"
#include "viewmodels/scene_editor_model.h"
#include "viewmodels/scene_list_model.h"
#include "viewmodels/switcher_view_model.h"

#if defined(FUSION_HAS_KEYCHAIN)
#include "keychain/keychain_secret_store.h"
#endif

#include <QCommandLineParser>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QFileInfo>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <chrono>
#include <cstdlib>
#include <memory>

using namespace fusion;

namespace {

// Delay before grabbing the window, so that layouts and fonts have settled.
constexpr int kScreenshotDelayMs = 1500;

} // namespace

int main(int argc, char* argv[])
{
#if defined(FUSION_HAS_WEBENGINE)
    browser::initializeBeforeApplication();
#endif
    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(QStringLiteral("FusionLiveStudio"));
    QGuiApplication::setApplicationName(QStringLiteral("FusionLiveStudio"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Fusion Live Studio"));
    QGuiApplication::setApplicationVersion(QStringLiteral(FUSION_VERSION));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icon/fusion_live_studio_256.png")));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Fusion Live Studio"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption screenshotOption(
        QStringLiteral("screenshot"),
        QStringLiteral("Render the main window to <file> and exit (smoke test / documentation)."),
        QStringLiteral("file"));
    parser.addOption(screenshotOption);
    const QCommandLineOption screenshotOpenOption(
        QStringLiteral("screenshot-open"),
        QStringLiteral("With --screenshot: open <dialog> first (settings[:page], add-input), to picture it."),
        QStringLiteral("dialog"));
    parser.addOption(screenshotOpenOption);
    const QCommandLineOption screenshotSizeOption(
        QStringLiteral("screenshot-size"),
        QStringLiteral("With --screenshot: size of the window, <width>x<height> (e.g. 1366x768), to check small screens."),
        QStringLiteral("size"));
    parser.addOption(screenshotSizeOption);
    parser.addPositionalArgument(QStringLiteral("project"),
                                 QStringLiteral("Project file (*.flsproj) to open."),
                                 QStringLiteral("[project]"));
    parser.process(app);

    // One application per user: a second start (another click on the icon, a project file
    // opened from the desktop) hands its project over to the running one, which comes to the
    // front. Screenshots and the endurance test run beside it.
    std::unique_ptr<ui::SingleInstance> singleInstance;
    if (!parser.isSet(screenshotOption) && ui::EnduranceDriver::folderFromEnvironment().isEmpty()) {
        singleInstance = std::make_unique<ui::SingleInstance>(
            ui::SingleInstance::nameFor(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)));
        const QString project = parser.positionalArguments().isEmpty()
                                    ? QString()
                                    : QFileInfo(parser.positionalArguments().constFirst()).absoluteFilePath();
        if (singleInstance->handOver(project)) {
            return EXIT_SUCCESS; // before the log: the running application has it
        }
    }

    const QString logDirectory =
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
            .filePath(QStringLiteral("logs"));
    if (auto logging = core::logging::initialize({logDirectory, true, 20}); !logging) {
        // Console logging still works; continue without a log file.
        qCWarning(lcCore).noquote() << logging.error().toString();
    }
    if (singleInstance && !singleInstance->listen()) {
        qCWarning(lcCore).noquote() << "Another start of the application cannot find this one:"
                                    << singleInstance->errorString();
    }
    const core::BuildInfo build{QStringLiteral(FUSION_VERSION), FUSION_BUILD_NUMBER, QStringLiteral(FUSION_BUILD_COMMIT),
                                FUSION_BUILD_CHANGES, QStringLiteral(FUSION_BUILD_TYPE)};
    qCInfo(lcCore).noquote() << core::describeBuild(build) << "starting;" << core::describeRuntime();

    core::AppSettings settings(core::AppSettings::defaultFilePath());
    if (auto loaded = settings.load(); !loaded) {
        qCWarning(lcCore).noquote() << loaded.error().toString();
    }

    if (auto gstreamer = media::initializeGStreamer(); !gstreamer) {
        // The application still runs (projects can be edited); inputs report the error.
        qCCritical(lcMedia).noquote() << gstreamer.error().toString();
    }

    // Declared before everything it watches, so it is destroyed last: it also ends the
    // process if a destructor hangs after the explicit shutdown steps below.
    int exitCode = EXIT_SUCCESS;
    core::ShutdownWatchdog shutdownWatchdog(
        [&exitCode](const QString& step, std::chrono::milliseconds budget) {
            core::ShutdownWatchdog::forceExit(step, budget, exitCode);
        });

    // Declaration order matters: sources and the program output must be destroyed before
    // the factory that owns the pipeline executor and the sample hubs, and the device
    // monitors must outlive them all.
    // The ASIO channels read before (Windows): listed in pairs from the first scan on.
    media::setKnownAsioChannels(settings.data().asioChannels);
    media::DeviceMonitor cameraMonitor(media::DeviceMonitor::Kind::Camera);
    media::DeviceMonitor audioInputMonitor(media::DeviceMonitor::Kind::AudioInput);
    media::DeviceMonitor audioOutputMonitor(media::DeviceMonitor::Kind::AudioOutput);
    // Started only when the user looks for NDI sources (discovery browses the network).
    media::DeviceMonitor ndiMonitor(media::DeviceMonitor::Kind::NdiSource);
    for (media::DeviceMonitor* monitor : {&cameraMonitor, &audioInputMonitor, &audioOutputMonitor}) {
        if (auto started = monitor->start(); !started) {
            qCWarning(lcMedia).noquote() << started.error().toString();
        }
    }
    // Endurance test (scripts/endurance): the application works a test project by itself.
    const QString enduranceFolder = ui::EnduranceDriver::folderFromEnvironment();
    // Credential store for stream keys and camera passwords. The endurance test keeps its
    // stream key in memory: no keychain prompt, nothing of the user's store is read.
    core::MemorySecretStore memorySecrets;
#if defined(FUSION_HAS_KEYCHAIN)
    keychain::KeychainSecretStore keychainSecrets(QStringLiteral("FusionLiveStudio"));
    core::SecretStore& secretStore =
        enduranceFolder.isEmpty() ? static_cast<core::SecretStore&>(keychainSecrets) : memorySecrets;
#else
    // No credential store in this build: secrets live for the session only.
    core::SecretStore& secretStore = memorySecrets;
#endif
    media::GstInputSourceFactory sourceFactory(&cameraMonitor, &audioInputMonitor);
    sourceFactory.setSecretStore(&secretStore); // IP camera passwords
    sourceFactory.setNdiMonitor(&ndiMonitor);   // NDI inputs wait for their source to come back
    // Remote guests: the guest server listens only while a remote guest input runs.
    guest::GuestServer guestServer(QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                                       .filePath(QStringLiteral("guest/certificate.pem")),
                                   &guest::makeSelfSignedPem);
    guestServer.setPort(settings.data().guestPort);
    sourceFactory.setGuestServer(&guestServer);
#if defined(FUSION_HAS_WEBENGINE)
    browser::WebPageRendererFactory webPages; // outlives the inputs that use it
    sourceFactory.setPageRendererFactory(webPages.function());
#endif
#if defined(FUSION_HAS_PDF)
    document::SlidePrograms slidePrograms;
#if defined(FUSION_HAS_WEBENGINE)
    document::OpenFonts openFonts(
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("fonts")));
    slidePrograms.push_back(std::make_unique<document::WebSlideProgram>(openFonts));
#endif
    slidePrograms.push_back(document::powerPoint());
    document::PresentationConverter presentations(
        std::move(slidePrograms),
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("slides")));
    document::DocumentRendererFactory documents(&presentations); // outlives the inputs and the QML engine
    sourceFactory.setDocumentRendererFactory(documents.function());
#endif
    slideshow::SlideshowRendererFactory slideshows; // outlives the inputs that use it
    sourceFactory.setSlideshowRendererFactory(slideshows.function());
#if defined(Q_OS_MACOS)
    capture::ScreenCaptureKit windowCapture; // outlives the inputs that use it
    sourceFactory.setWindowCaptureSystem(&windowCapture);
#elif defined(Q_OS_WIN)
    capture::WindowsCapture windowCapture; // outlives the inputs that use it
    sourceFactory.setWindowCaptureSystem(&windowCapture);
#endif
    media::GstSceneSourceFactory sceneFactory(sourceFactory.sampleHub());
    media::GstProgramOutput programOutput(sourceFactory.sampleHub());
    media::GstAudioEngine audioEngine(sourceFactory.audioHub(), &audioOutputMonitor);
    // The engine's latency (Settings › Application › Sound), before it starts; a change builds it again.
    audioEngine.setLatency(audio::latencyFromSetting(settings.data().audioLatency));

    application::ProjectManager projectManager;
#if defined(FUSION_HAS_PDF)
    // Pages of documents change like Preview goes to Program: with a fade (for any transition
    // but Cut), or at once.
    const auto followTransition = [&projectManager, &documents]() {
        const auto& project = projectManager.currentProject();
        const bool fade = project && project->transition.type != application::TransitionType::Cut;
        documents.setPageFade(fade ? project->transition.durationMs : 0);
    };
    QObject::connect(&projectManager, &application::ProjectManager::transitionChanged, &projectManager, followTransition);
    followTransition();
#endif
    // Autosave: recovery copies of unsaved changes, offered after a crash. Before any
    // project is opened, so the one opened at start is checked too.
    application::ProjectRecovery projectRecovery(
        projectManager, QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
                            .filePath(QStringLiteral("recovery")));
    const auto applyAutosaveSettings = [&projectRecovery, &settings]() {
        projectRecovery.setEnabled(settings.data().autosave);
        projectRecovery.setIntervalMs(settings.data().autosaveSeconds * 1000);
    };
    applyAutosaveSettings();
    inputs::InputManager inputManager(projectManager, sourceFactory);
    switcher::Switcher liveSwitcher(projectManager, programOutput);
    // Connected to the switcher before the view models, so a scene's source exists when
    // the views react to it being selected.
    sceneFactory.setAlphaSources([&projectManager](const QUuid& inputId) {
        const application::InputDefinition* input = projectManager.findInput(inputId);
        return input && application::hasAlpha(*input);
    });
    scenes::SceneManager sceneManager(projectManager, liveSwitcher, sceneFactory);
    QObject::connect(&inputManager, &inputs::InputManager::sourceReplaced, &sceneManager,
                     &scenes::SceneManager::refresh);
    audio::AudioMixer audioMixer(projectManager, liveSwitcher, audioEngine);
    playback::PlaybackDirector playbackDirector(projectManager, liveSwitcher, inputManager);
    ui::ProjectViewModel projectViewModel(projectManager, settings);
    projectViewModel.setRecovery(&projectRecovery);
    ui::InputListModel inputListModel(projectManager, inputManager, liveSwitcher, &cameraMonitor,
                                      &audioInputMonitor);
    inputListModel.setNdiMonitor(&ndiMonitor);
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    inputListModel.setWindowCaptureSystem(&windowCapture);
#endif
    inputListModel.setSecretStore(&secretStore);
    inputListModel.setGuestServer(&guestServer);
    ui::SwitcherViewModel switcherViewModel(projectManager, inputManager, sceneManager,
                                            liveSwitcher, programOutput);
    ui::SceneListModel sceneListModel(projectManager, liveSwitcher);
    ui::SceneEditorModel sceneEditorModel(projectManager, liveSwitcher);
    ui::PictureEditorModel pictureEditorModel(projectManager, inputManager, liveSwitcher);
    ui::PlaybackControlModel playbackControlModel(projectManager, inputManager, liveSwitcher,
                                                  playbackDirector);
    ui::PlaybackControlModel programPlaybackModel(projectManager, inputManager, liveSwitcher,
                                                  playbackDirector,
                                                  ui::PlaybackControlModel::Monitor::Program);
    ui::DocumentControlModel previewDocumentModel(projectManager, inputManager, liveSwitcher,
                                                  ui::DocumentControlModel::Monitor::Preview);
    ui::DocumentControlModel programDocumentModel(projectManager, inputManager, liveSwitcher,
                                                  ui::DocumentControlModel::Monitor::Program);
    ui::PageKeysModel previewPageKeysModel(projectManager, inputManager, liveSwitcher,
                                           ui::PageKeysModel::Monitor::Preview);
    ui::PageKeysModel programPageKeysModel(projectManager, inputManager, liveSwitcher,
                                           ui::PageKeysModel::Monitor::Program);
    ui::AudioMixerModel audioMixerModel(projectManager, audioMixer, audioEngine, settings,
                                        &audioOutputMonitor);

    // Streaming and recording: one encoder pipeline per output, fed from the hubs.
    media::GstOutputSinkFactory outputFactory(sourceFactory.sampleHub(), sourceFactory.audioHub());
    streaming::StreamingManager streamingManager(projectManager, outputFactory, secretStore);
    streaming::NdiOutput ndiOutput(projectManager, outputFactory);
    ui::NdiOutputModel ndiOutputModel(ndiOutput, settings);
    // Program as a camera for other applications (Windows 11).
    media::VirtualCamera virtualCamera(sourceFactory.sampleHub());
    ui::VirtualCameraModel virtualCameraModel(virtualCamera);
    ui::AppSettingsModel appSettingsModel(settings);
    QObject::connect(&appSettingsModel, &ui::AppSettingsModel::changed, &audioEngine, [&audioEngine, &settings]() {
        audioEngine.setLatency(audio::latencyFromSetting(settings.data().audioLatency));
    });
    ui::ClockModel clockModel(settings);
    // MIDI controller of this machine: its buttons and faders work the switcher and the mixer.
    midi::MidiController midiController(midi::makeSystemMidiInput());
    midiController.setMappings(midi::mappingsFromJson(settings.data().midiMappings));
    if (!settings.data().midiPort.isEmpty()) {
        (void)midiController.setPort(settings.data().midiPort); // logged there
    }
    ui::MidiModel midiModel(midiController, settings);
    ui::AsioChannelsModel asioChannelsModel(settings, &audioInputMonitor, &audioOutputMonitor);
    QObject::connect(&midiController, &midi::MidiController::commandTriggered, &switcherViewModel,
                     [&](const midi::MidiCommand& command) {
                         const auto channelId = [&]() {
                             const QModelIndex row = audioMixerModel.index(command.slot - 1, 0);
                             return row.isValid() ? row.data(ui::AudioMixerModel::InputIdRole).toString() : QString();
                         };
                         const double faderDb = ui::AudioMixerModel::minFaderDb() +
                                                command.value * (ui::AudioMixerModel::maxFaderDb() - ui::AudioMixerModel::minFaderDb());
                         switch (command.action) {
                         case midi::MidiAction::Cut:
                             switcherViewModel.cut();
                             break;
                         case midi::MidiAction::Auto:
                             switcherViewModel.autoTransition();
                             break;
                         case midi::MidiAction::Preview:
                             inputListModel.setPreviewInputAt(command.slot - 1);
                             break;
                         case midi::MidiAction::MasterVolume:
                             audioMixerModel.setMasterVolumeDb(faderDb);
                             break;
                         case midi::MidiAction::MasterMute:
                             audioMixerModel.setMasterMuted(!audioMixerModel.masterMuted());
                             break;
                         case midi::MidiAction::ChannelVolume:
                             if (const QString id = channelId(); !id.isEmpty()) {
                                 audioMixerModel.setVolumeDb(id, faderDb);
                             }
                             break;
                         case midi::MidiAction::ChannelMute:
                             if (const QString id = channelId(); !id.isEmpty()) {
                                 const QModelIndex row = audioMixerModel.index(command.slot - 1, 0);
                                 audioMixerModel.setMuted(id, !row.data(ui::AudioMixerModel::MutedRole).toBool());
                             }
                             break;
                         }
                     });
#if defined(FUSION_HAS_PDF)
    const auto chooseSlideProgram = [&]() {
        presentations.setProgram(settings.data().slideConverter);
#if defined(FUSION_HAS_WEBENGINE)
        openFonts.setDownloads(settings.data().downloadFonts);
#endif
    };
    QObject::connect(&appSettingsModel, &ui::AppSettingsModel::changed, &appSettingsModel, chooseSlideProgram);
    QObject::connect(&appSettingsModel, &ui::AppSettingsModel::changed, &projectRecovery, applyAutosaveSettings);
    inputManager.setThumbnailFps(settings.data().tileFps);
    QObject::connect(&appSettingsModel, &ui::AppSettingsModel::changed, &inputManager,
                     [&inputManager, &settings]() { inputManager.setThumbnailFps(settings.data().tileFps); });
    chooseSlideProgram();
#endif
    // PTZ cameras (ONVIF); the selected camera follows the input on Preview.
    ptz::OnvifAdapterFactory ptzAdapterFactory;
    ptz::PtzManager ptzManager(projectManager, ptzAdapterFactory, secretStore);
    QObject::connect(&liveSwitcher, &switcher::Switcher::previewChanged, &ptzManager,
                     [&]() { ptzManager.setPreviewInput(liveSwitcher.preview()); });
    ui::PtzViewModel ptzViewModel(projectManager, ptzManager, secretStore);
    // Reconnect on an IP camera input connects its PTZ control again too.
    QObject::connect(&inputListModel, &ui::InputListModel::reconnectRequested, &ptzManager,
                     [&](const QUuid& inputId) {
                         if (const QUuid camera = ptzManager.cameraForInput(inputId); !camera.isNull()) {
                             ptzManager.reconnect(camera);
                         }
                     });
    // Recordings and snapshots go to the application's output folder (Application Settings),
    // unless the project has its own recording folder.
    recording::RecordingManager recordingManager(projectManager, outputFactory,
                                                 settings.effectiveOutputFolder());
    media::GstRemuxer remuxer;
    recordingManager.setRemuxer(&remuxer);
    // Instant replay: rolling program buffer and cut replays in a work folder of this
    // process, removed at exit. Folders of earlier runs that did not exit cleanly go first.
    const QString replayRoot =
        QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).filePath(QStringLiteral("replay"));
    if (const int stale = replay::ReplayManager::removeStaleWorkDirectories(replayRoot); stale > 0) {
        qCInfo(lcOutput) << "Removed" << stale << "replay folder(s) left by earlier runs";
    }
    replay::ReplayManager replayManager(
        projectManager, inputManager, outputFactory, remuxer,
        QDir(replayRoot).filePath(QString::number(QCoreApplication::applicationPid())));
    ui::ReplayViewModel replayViewModel(projectManager, replayManager, liveSwitcher);
    // Full speed with the window in the background: other applications in front must not
    // make the mix late (Windows' power throttling).
    if (auto fullSpeed = power::keepFullSpeedInBackground(); !fullSpeed) {
        qCWarning(lcCore).noquote() << fullSpeed.error().toString();
    }
    // No screensaver or display sleep while the application runs (a setting, on by default).
    power::DisplaySleepInhibitor sleepInhibitor(
        QStringLiteral("Fusion Live Studio is running a live production"));
    ui::DisplayOutputModel displayOutputModel(settings, &sleepInhibitor);
    core::ResourceMonitor resourceMonitor;
    ui::HealthLogger healthLogger(projectManager, inputManager, programOutput, sourceFactory.sampleHub());
    const auto autoEncoder = media::GstOutputSink::selectVideoEncoder(application::VideoEncoderChoice::Auto);
    ui::OutputViewModel outputViewModel(
        projectManager, streamingManager, recordingManager, resourceMonitor,
        autoEncoder ? autoEncoder.value() : QString(), &replayManager);
    QObject::connect(&appSettingsModel, &ui::AppSettingsModel::changed, &outputViewModel,
                     [&outputViewModel, &settings]() {
                         outputViewModel.setDefaultRecordingDirectory(settings.effectiveOutputFolder());
                     });
    ui::SnapshotModel snapshotModel(projectManager, programOutput, recordingManager);
    // Cache: converted presentations and the fonts downloaded for them.
    ui::StorageModel::Cache cache;
#if defined(FUSION_HAS_PDF)
    cache.folders.append(presentations.directory());
#if defined(FUSION_HAS_WEBENGINE)
    cache.folders.append(openFonts.directory());
    cache.clear = [&presentations, &openFonts]() { return presentations.clearCache([&openFonts]() { openFonts.clear(); }); };
#else
    cache.clear = [&presentations]() { return presentations.clearCache(); };
#endif
#endif
    ui::StorageModel storageModel(std::move(cache), core::logging::currentLogFilePath());
    ui::PreflightModel preflightModel(projectManager, inputManager, liveSwitcher, programOutput,
                                      audioEngine, streamingManager, recordingManager, outputViewModel,
                                      settings);
    // The integrated loudness covers the stream: it starts again when streaming starts.
    QObject::connect(&streamingManager, &streaming::StreamingManager::statusChanged, &audioEngine,
                     [&streamingManager, &audioEngine, wasActive = false]() mutable {
                         const bool active = streamingManager.isActive();
                         if (active && !wasActive) {
                             audioEngine.resetLoudness();
                         }
                         wasActive = active;
                     });

    // The Basic style is fully customizable, which the dark broadcast theme requires.
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    QQmlApplicationEngine engine;
    engine.addImageProvider(QLatin1String(ui::IconProvider::kName), new ui::IconProvider); // owned by the engine
    engine.addImageProvider(QLatin1String(slideshow::SlideThumbnailProvider::kName),
                            new slideshow::SlideThumbnailProvider); // owned by the engine
#if defined(FUSION_HAS_PDF)
    engine.addImageProvider(QLatin1String(document::DocumentThumbnailProvider::kName),
                            new document::DocumentThumbnailProvider(documents.thread(), &presentations)); // owned by the engine
#endif
    engine.setInitialProperties(
        {{QStringLiteral("projectViewModel"), QVariant::fromValue(&projectViewModel)},
         {QStringLiteral("inputListModel"), QVariant::fromValue(&inputListModel)},
         {QStringLiteral("switcherViewModel"), QVariant::fromValue(&switcherViewModel)},
         {QStringLiteral("sceneListModel"), QVariant::fromValue(&sceneListModel)},
         {QStringLiteral("sceneEditorModel"), QVariant::fromValue(&sceneEditorModel)},
         {QStringLiteral("pictureEditorModel"), QVariant::fromValue(&pictureEditorModel)},
         {QStringLiteral("audioMixerModel"), QVariant::fromValue(&audioMixerModel)},
         {QStringLiteral("playbackControlModel"), QVariant::fromValue(&playbackControlModel)},
         {QStringLiteral("programPlaybackModel"), QVariant::fromValue(&programPlaybackModel)},
         {QStringLiteral("previewDocumentModel"), QVariant::fromValue(&previewDocumentModel)},
         {QStringLiteral("programDocumentModel"), QVariant::fromValue(&programDocumentModel)},
         {QStringLiteral("previewPageKeysModel"), QVariant::fromValue(&previewPageKeysModel)},
         {QStringLiteral("programPageKeysModel"), QVariant::fromValue(&programPageKeysModel)},
         {QStringLiteral("outputViewModel"), QVariant::fromValue(&outputViewModel)},
         {QStringLiteral("preflightModel"), QVariant::fromValue(&preflightModel)},
         {QStringLiteral("replayViewModel"), QVariant::fromValue(&replayViewModel)},
         {QStringLiteral("displayOutputModel"), QVariant::fromValue(&displayOutputModel)},
         {QStringLiteral("ndiOutputModel"), QVariant::fromValue(&ndiOutputModel)},
         {QStringLiteral("virtualCameraModel"), QVariant::fromValue(&virtualCameraModel)},
         {QStringLiteral("clockModel"), QVariant::fromValue(&clockModel)},
         {QStringLiteral("snapshotModel"), QVariant::fromValue(&snapshotModel)},
         {QStringLiteral("storageModel"), QVariant::fromValue(&storageModel)},
         {QStringLiteral("ptzViewModel"), QVariant::fromValue(&ptzViewModel)},
         // A screenshot has the window's own size, whatever the display.
         {QStringLiteral("startMode"), parser.isSet(screenshotOption) ? QStringLiteral("windowed")
                                                                      : settings.data().windowMode},
         {QStringLiteral("appSettingsModel"), QVariant::fromValue(&appSettingsModel)},
         {QStringLiteral("midiModel"), QVariant::fromValue(&midiModel)},
         {QStringLiteral("asioChannelsModel"), QVariant::fromValue(&asioChannelsModel)}});
    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        []() {
            qCCritical(lcUi) << "Failed to create the main window";
            QCoreApplication::exit(EXIT_FAILURE);
        },
        Qt::QueuedConnection);
    engine.loadFromModule("FusionLiveStudio", "Main");

    // Closing the main window (after its unsaved and live checks) ends the application,
    // also while the display output window is open on another screen: Qt would otherwise
    // keep running until the last window is closed.
    if (const auto roots = engine.rootObjects(); !roots.isEmpty()) {
        if (auto* mainWindow = qobject_cast<QQuickWindow*>(roots.constFirst())) {
            healthLogger.watchWindow(mainWindow);
            QObject::connect(mainWindow, &QWindow::visibleChanged, &app,
                             [&displayOutputModel](bool visible) {
                                 if (!visible) {
                                     qCInfo(lcUi) << "Main window closed; quitting";
                                     displayOutputModel.close();
                                     QCoreApplication::quit();
                                 }
                             });
        }
    }

    if (singleInstance) {
        const auto roots = engine.rootObjects();
        if (auto* mainWindow = roots.isEmpty() ? nullptr : qobject_cast<QQuickWindow*>(roots.constFirst())) {
            app.installEventFilter(singleInstance.get());
            QObject::connect(singleInstance.get(), &ui::SingleInstance::activationRequested, mainWindow,
                             [mainWindow, &projectManager](const QString& projectPath) {
                                 qCInfo(lcUi) << "Another start of the application: this window comes to the front";
                                 // Minimised: shown again in its own state (full screen, maximised).
                                 if (mainWindow->windowStates() & Qt::WindowMinimized) {
                                     mainWindow->setWindowStates(mainWindow->windowStates() & ~Qt::WindowMinimized);
                                 }
                                 if (!mainWindow->isVisible()) {
                                     mainWindow->show();
                                 }
                                 mainWindow->raise();
                                 mainWindow->requestActivate();
                                 if (!projectPath.isEmpty() && projectPath != projectManager.currentFilePath()) {
                                     // As File › Open Recent: unsaved changes are asked about first.
                                     QMetaObject::invokeMethod(mainWindow, "openRecent",
                                                               Q_ARG(QVariant, QVariant(projectPath)));
                                 }
                             });
        }
    }

    if (!parser.positionalArguments().isEmpty()) {
        // Errors are reported through the view model's error dialog.
        projectViewModel.openProject(QUrl::fromLocalFile(parser.positionalArguments().constFirst()));
    } else if (settings.data().openLastProject && !settings.data().recentProjects.isEmpty()
               && !parser.isSet(screenshotOption)) {
        projectViewModel.openProject(QUrl::fromLocalFile(settings.data().recentProjects.constFirst()));
    }

    if (parser.isSet(screenshotOption)) {
        const auto roots = engine.rootObjects();
        auto* window = roots.isEmpty() ? nullptr : qobject_cast<QQuickWindow*>(roots.constFirst());
        if (!window) {
            qCCritical(lcUi) << "Cannot take screenshot: main window was not created";
            core::logging::shutdown();
            return EXIT_FAILURE;
        }
        const QString path = parser.value(screenshotOption);
        if (parser.isSet(screenshotSizeOption)) {
            const QStringList parts = parser.value(screenshotSizeOption).split(QLatin1Char('x'));
            bool widthOk = false;
            bool heightOk = false;
            const int width = parts.size() == 2 ? parts[0].toInt(&widthOk) : 0;
            const int height = parts.size() == 2 ? parts[1].toInt(&heightOk) : 0;
            if (widthOk && heightOk && width > 0 && height > 0) {
                // The window's minimum size still applies, as on a real screen.
                window->resize(width, height);
            } else {
                qCWarning(lcUi) << "Ignoring --screenshot-size" << parser.value(screenshotSizeOption)
                                << "(expected <width>x<height>)";
            }
        }
        if (parser.isSet(screenshotOpenOption)) {
            QMetaObject::invokeMethod(window, "openForScreenshot",
                                      Q_ARG(QVariant, parser.value(screenshotOpenOption)));
        }
        QTimer::singleShot(kScreenshotDelayMs, &app, [window, path]() {
            const QImage image = window->grabWindow();
            const bool saved = !image.isNull() && image.save(path);
            if (saved) {
                qCInfo(lcUi) << "Saved screenshot to" << path;
            } else {
                qCCritical(lcUi) << "Failed to save screenshot to" << path;
            }
            QCoreApplication::exit(saved ? EXIT_SUCCESS : EXIT_FAILURE);
        });
    }

    std::unique_ptr<ui::EnduranceDriver> endurance;
    if (!enduranceFolder.isEmpty()) {
        endurance = std::make_unique<ui::EnduranceDriver>(enduranceFolder, projectManager, liveSwitcher,
                                                          recordingManager, streamingManager, replayManager);
        if (!endurance->start()) {
            core::logging::shutdown();
            return EXIT_FAILURE;
        }
    }

    healthLogger.start();
    exitCode = QGuiApplication::exec();
    endurance.reset();
    qCInfo(lcCore) << "Exiting with code" << exitCode;
    healthLogger.stop();
    using namespace std::chrono_literals;
    // Each step gets a budget; a step that hangs ends the process (logged) instead of
    // leaving it running without a window.
    // Finish the recording file and close the stream before their sources stop.
    shutdownWatchdog.step(QStringLiteral("recording"), 15s);
    recordingManager.shutdown(10000);
    shutdownWatchdog.step(QStringLiteral("stream"), 8s);
    streamingManager.shutdown(3000);
    shutdownWatchdog.step(QStringLiteral("NDI output"), 6s);
    ndiOutput.shutdown(3000);
    shutdownWatchdog.step(QStringLiteral("virtual camera"), 6s);
    virtualCamera.shutdown(3000);
    shutdownWatchdog.step(QStringLiteral("replay buffer"), 8s);
    replayManager.shutdown();
    // Stop pipelines while the QML scene (and its video sinks) still exists.
    shutdownWatchdog.step(QStringLiteral("audio mixer"), 8s);
    audioMixer.shutdown();
    shutdownWatchdog.step(QStringLiteral("program output"), 8s);
    liveSwitcher.shutdown();
    shutdownWatchdog.step(QStringLiteral("scenes"), 8s);
    sceneManager.shutdown();
    shutdownWatchdog.step(QStringLiteral("inputs"), 8s);
    inputManager.shutdown();
    // The objects' destructors run after main returns; still watched, but no longer logged
    // to the file.
    shutdownWatchdog.step(QStringLiteral("releasing resources"), 10s);
    qCInfo(lcCore) << "Shutdown complete; releasing resources";
    core::logging::shutdown();
    // Windows: no clean-up of the libraries once main's objects are gone (the NDI runtime
    // would wait forever there after an NDI input ran).
    core::ShutdownWatchdog::endWithoutLibraryCleanup(exitCode);
    return exitCode;
}
