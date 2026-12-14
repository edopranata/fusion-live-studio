#include "application/project_manager.h"
#include "core/secret_store.h"
#include "ptz/ptz_manager.h"

#include <QSignalSpy>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <vector>

using namespace fusion;
using application::PtzCameraDefinition;
using ptz::PtzAdapter;
using ptz::PtzConnectionState;

namespace {

// Records commands; connects immediately.
class FakePtzAdapter final : public PtzAdapter {
public:
    struct Move {
        double pan, tilt, zoom;
    };

    void connectTo(const ptz::PtzEndpoint& endpoint) override
    {
        endpoints.push_back(endpoint);
        setState(PtzConnectionState::Connected);
    }
    void disconnectFrom() override
    {
        ++disconnects;
        setState(PtzConnectionState::Disconnected);
    }
    void move(double pan, double tilt, double zoom) override { moves.push_back({pan, tilt, zoom}); }
    void stop() override { ++stops; }
    void focus(double speed) override { focusSpeeds.push_back(speed); }
    void setAutoFocus(bool enabled) override { autoFocus = enabled; }
    void gotoPreset(const QString& token, double speed) override
    {
        presetCalls.push_back(token);
        lastSpeed = speed;
    }
    void savePreset(const QString& token, const QString& name) override
    {
        saved.push_back(token + QLatin1Char('|') + name);
    }
    void home(double speed) override
    {
        ++homes;
        lastSpeed = speed;
    }
    void refreshPresets() override {}

    void failWith(const QString& message) { setState(PtzConnectionState::Error, message); }

    std::vector<ptz::PtzEndpoint> endpoints;
    std::vector<Move> moves;
    std::vector<double> focusSpeeds;
    std::vector<QString> presetCalls;
    std::vector<QString> saved;
    int stops = 0;
    int homes = 0;
    int disconnects = 0;
    bool autoFocus = false;
    double lastSpeed = 0.0;
};

class FakeFactory final : public ptz::PtzAdapterFactory {
public:
    std::unique_ptr<PtzAdapter> create(application::PtzProtocol) override
    {
        auto adapter = std::make_unique<FakePtzAdapter>();
        created.push_back(adapter.get());
        return adapter;
    }
    std::vector<FakePtzAdapter*> created;
};

class PtzManagerTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        application::ProjectSettings settings;
        settings.name = QStringLiteral("Show");
        ASSERT_TRUE(m_projects.createProject(m_dir.filePath(QStringLiteral("show.flsproj")), settings));
    }

    PtzCameraDefinition addCamera(const QString& name, int panTiltSpeed = 50, int zoomSpeed = 50,
                                  const QUuid& inputId = {})
    {
        PtzCameraDefinition camera;
        camera.name = name;
        camera.address = QStringLiteral("10.0.0.%1").arg(m_projects.currentProject()->ptzCameras.size() + 2);
        camera.username = QStringLiteral("admin");
        camera.panTiltSpeed = panTiltSpeed;
        camera.zoomSpeed = zoomSpeed;
        camera.inputId = inputId;
        auto added = m_projects.addPtzCamera(camera);
        EXPECT_TRUE(added);
        return added ? added.value() : camera;
    }

    QUuid addInput(const QString& name)
    {
        auto input = m_projects.addInput(
            application::makeInputDefinition(application::InputType::TestPattern, name));
        EXPECT_TRUE(input);
        return input ? input.value().id : QUuid();
    }

    QTemporaryDir m_dir;
    application::ProjectManager m_projects;
    core::MemorySecretStore m_secrets;
    FakeFactory m_factory;
};

} // namespace

TEST_F(PtzManagerTest, ConnectsEachCameraWithItsStoredPassword)
{
    ptz::PtzManager manager(m_projects, m_factory, m_secrets);
    const QUuid id = QUuid::createUuid();
    m_secrets.writeSecret(application::ptzPasswordAccount(id), QStringLiteral("s3cret"),
                          [](core::Result<void>) {});
    PtzCameraDefinition camera;
    camera.id = id;
    camera.name = QStringLiteral("Stage");
    camera.address = QStringLiteral("10.0.0.9");
    camera.username = QStringLiteral("admin");
    ASSERT_TRUE(m_projects.addPtzCamera(camera));

    ASSERT_EQ(m_factory.created.size(), 1u);
    FakePtzAdapter* adapter = m_factory.created.front();
    ASSERT_EQ(adapter->endpoints.size(), 1u);
    EXPECT_EQ(adapter->endpoints.front().address, QStringLiteral("10.0.0.9"));
    EXPECT_EQ(adapter->endpoints.front().username, QStringLiteral("admin"));
    EXPECT_EQ(adapter->endpoints.front().password, QStringLiteral("s3cret"));
    EXPECT_EQ(manager.adapter(id), adapter);
    EXPECT_EQ(manager.selectedCamera(), id); // the first camera is selected
}

TEST_F(PtzManagerTest, CommandsAreScaledByTheCameraSpeeds)
{
    ptz::PtzManager manager(m_projects, m_factory, m_secrets);
    addCamera(QStringLiteral("Stage"), 40, 20);
    FakePtzAdapter* adapter = m_factory.created.front();

    manager.move(1.0, -0.5);
    manager.zoom(-1.0);
    manager.move(3.0, 0.0); // clamped to the unit range first
    ASSERT_EQ(adapter->moves.size(), 3u);
    EXPECT_DOUBLE_EQ(adapter->moves[0].pan, 0.4);
    EXPECT_DOUBLE_EQ(adapter->moves[0].tilt, -0.2);
    EXPECT_DOUBLE_EQ(adapter->moves[0].zoom, 0.0);
    EXPECT_DOUBLE_EQ(adapter->moves[1].zoom, -0.2);
    EXPECT_DOUBLE_EQ(adapter->moves[2].pan, 0.4);

    manager.stop();
    EXPECT_EQ(adapter->stops, 1);
    manager.gotoPreset(QStringLiteral("3"));
    EXPECT_EQ(adapter->presetCalls, std::vector<QString>{QStringLiteral("3")});
    EXPECT_DOUBLE_EQ(adapter->lastSpeed, 0.4);
    manager.home();
    EXPECT_EQ(adapter->homes, 1);
    manager.savePreset(QString(), QStringLiteral("  Pulpit "));
    EXPECT_EQ(adapter->saved, std::vector<QString>{QStringLiteral("|Pulpit")});
    manager.setAutoFocus(true);
    EXPECT_TRUE(adapter->autoFocus);
    manager.focus(1.0);
    ASSERT_FALSE(adapter->focusSpeeds.empty());
    EXPECT_GT(adapter->focusSpeeds.back(), 0.0);
}

TEST_F(PtzManagerTest, CommandsForAGivenCameraLeaveTheSelectionAlone)
{
    const QUuid stageInput = addInput(QStringLiteral("Stage cam"));
    const QUuid wideInput = addInput(QStringLiteral("Wide cam"));
    ptz::PtzManager manager(m_projects, m_factory, m_secrets);
    const PtzCameraDefinition stage = addCamera(QStringLiteral("Stage"), 50, 50, stageInput);
    const PtzCameraDefinition wide = addCamera(QStringLiteral("Wide"), 40, 20, wideInput);
    ASSERT_EQ(m_factory.created.size(), 2u);
    FakePtzAdapter* stageAdapter = m_factory.created[0];
    FakePtzAdapter* wideAdapter = m_factory.created[1];
    ASSERT_EQ(manager.selectedCamera(), stage.id);

    EXPECT_EQ(manager.cameraForInput(wideInput), wide.id);
    EXPECT_EQ(manager.cameraForInput(stageInput), stage.id);
    EXPECT_TRUE(manager.cameraForInput(addInput(QStringLiteral("Unlinked"))).isNull());
    EXPECT_TRUE(manager.cameraForInput(QUuid()).isNull());

    // Scaled by that camera's speeds, sent to it only.
    manager.moveCamera(wide.id, -1.0, 0.5);
    manager.zoomCamera(wide.id, 1.0);
    manager.stopCamera(wide.id);
    manager.gotoPresetOn(wide.id, QStringLiteral("2"));
    ASSERT_EQ(wideAdapter->moves.size(), 2u);
    EXPECT_DOUBLE_EQ(wideAdapter->moves[0].pan, -0.4);
    EXPECT_DOUBLE_EQ(wideAdapter->moves[0].tilt, 0.2);
    EXPECT_DOUBLE_EQ(wideAdapter->moves[1].zoom, 0.2);
    EXPECT_EQ(wideAdapter->stops, 1);
    EXPECT_EQ(wideAdapter->presetCalls, std::vector<QString>{QStringLiteral("2")});
    EXPECT_DOUBLE_EQ(wideAdapter->lastSpeed, 0.4);
    manager.homeCamera(wide.id);
    EXPECT_EQ(wideAdapter->homes, 1);
    EXPECT_EQ(stageAdapter->homes, 0);
    EXPECT_TRUE(stageAdapter->moves.empty());
    EXPECT_EQ(stageAdapter->stops, 0);
    EXPECT_EQ(manager.selectedCamera(), stage.id);

    // Unknown cameras are ignored.
    manager.moveCamera(QUuid::createUuid(), 1.0, 1.0);
    manager.stopCamera(QUuid());
    EXPECT_EQ(wideAdapter->moves.size(), 2u);
}

TEST_F(PtzManagerTest, SelectionFollowsThePreviewInputLink)
{
    const QUuid stageInput = addInput(QStringLiteral("Stage cam"));
    const QUuid wideInput = addInput(QStringLiteral("Wide cam"));
    ptz::PtzManager manager(m_projects, m_factory, m_secrets);
    const PtzCameraDefinition stage = addCamera(QStringLiteral("Stage"), 50, 50, stageInput);
    const PtzCameraDefinition wide = addCamera(QStringLiteral("Wide"), 50, 50, wideInput);
    EXPECT_EQ(manager.selectedCamera(), stage.id);

    QSignalSpy selected(&manager, &ptz::PtzManager::selectedCameraChanged);
    manager.setPreviewInput(wideInput);
    EXPECT_EQ(manager.selectedCamera(), wide.id);
    EXPECT_EQ(selected.count(), 1);
    // Switching cameras stops the one that was being driven.
    EXPECT_EQ(m_factory.created.front()->stops, 1);

    manager.setPreviewInput(addInput(QStringLiteral("Unlinked")));
    EXPECT_EQ(manager.selectedCamera(), wide.id); // unlinked input: selection stays

    manager.setFollowsPreview(false);
    manager.setPreviewInput(stageInput);
    EXPECT_EQ(manager.selectedCamera(), wide.id);
    manager.setFollowsPreview(true); // follows the current Preview again
    EXPECT_EQ(manager.selectedCamera(), stage.id);
}

TEST_F(PtzManagerTest, AddressChangeReconnectsAndRemovalDisconnects)
{
    ptz::PtzManager manager(m_projects, m_factory, m_secrets);
    PtzCameraDefinition camera = addCamera(QStringLiteral("Stage"));
    FakePtzAdapter* adapter = m_factory.created.front();
    ASSERT_EQ(adapter->endpoints.size(), 1u);

    camera.panTiltSpeed = 90; // speed only: no reconnect
    ASSERT_TRUE(m_projects.updatePtzCamera(camera));
    EXPECT_EQ(adapter->endpoints.size(), 1u);

    camera.address = QStringLiteral("10.0.0.99");
    ASSERT_TRUE(m_projects.updatePtzCamera(camera));
    ASSERT_EQ(adapter->endpoints.size(), 2u);
    EXPECT_EQ(adapter->endpoints.back().address, QStringLiteral("10.0.0.99"));

    QSignalSpy selected(&manager, &ptz::PtzManager::selectedCameraChanged);
    ASSERT_TRUE(m_projects.removePtzCamera(camera.id));
    EXPECT_EQ(manager.adapter(camera.id), nullptr);
    EXPECT_TRUE(manager.selectedCamera().isNull());
    EXPECT_EQ(selected.count(), 1);
    manager.move(1.0, 0.0); // no camera: ignored
}

TEST_F(PtzManagerTest, SetPasswordStoresItAndReconnects)
{
    ptz::PtzManager manager(m_projects, m_factory, m_secrets);
    const PtzCameraDefinition camera = addCamera(QStringLiteral("Stage"));
    FakePtzAdapter* adapter = m_factory.created.front();
    EXPECT_TRUE(adapter->endpoints.back().password.isEmpty());

    bool done = false;
    manager.setPassword(camera.id, QStringLiteral("new-pass"), [&](core::Result<void> result) {
        EXPECT_TRUE(result);
        done = true;
    });
    EXPECT_TRUE(done);
    ASSERT_EQ(adapter->endpoints.size(), 2u);
    EXPECT_EQ(adapter->endpoints.back().password, QStringLiteral("new-pass"));

    QString stored;
    m_secrets.readSecret(application::ptzPasswordAccount(camera.id),
                         [&](core::Result<QString> secret) { stored = secret.value(); });
    EXPECT_EQ(stored, QStringLiteral("new-pass"));
}

TEST_F(PtzManagerTest, ConnectionErrorsAreReported)
{
    ptz::PtzManager manager(m_projects, m_factory, m_secrets);
    const PtzCameraDefinition camera = addCamera(QStringLiteral("Stage"));
    QSignalSpy failed(&manager, &ptz::PtzManager::commandFailed);
    QSignalSpy state(&manager, &ptz::PtzManager::cameraStateChanged);
    m_factory.created.front()->failWith(QStringLiteral("Cannot reach the camera"));
    ASSERT_EQ(failed.count(), 1);
    EXPECT_EQ(failed.front().at(0).toUuid(), camera.id);
    EXPECT_EQ(failed.front().at(1).toString(), QStringLiteral("Cannot reach the camera"));
    EXPECT_EQ(state.count(), 1);
}

TEST_F(PtzManagerTest, ClosingTheProjectDisconnectsAllCameras)
{
    ptz::PtzManager manager(m_projects, m_factory, m_secrets);
    addCamera(QStringLiteral("A"));
    addCamera(QStringLiteral("B"));
    ASSERT_EQ(m_factory.created.size(), 2u);
    FakePtzAdapter* a = m_factory.created[0];
    // Adapters are destroyed with the entries; check through the signal before that.
    int disconnectsSeen = 0;
    QObject::connect(a, &PtzAdapter::stateChanged, [&]() {
        if (a->state() == PtzConnectionState::Disconnected) {
            ++disconnectsSeen;
        }
    });
    m_projects.closeProject();
    EXPECT_EQ(disconnectsSeen, 1);
    EXPECT_TRUE(manager.selectedCamera().isNull());
}
