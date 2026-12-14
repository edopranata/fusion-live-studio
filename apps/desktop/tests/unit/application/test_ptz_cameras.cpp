#include "application/input_definition.h"
#include "application/project_manager.h"
#include "application/project_serializer.h"
#include "application/ptz_camera.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <gtest/gtest.h>

using namespace fusion;
using application::InputDefinition;
using application::InputType;
using application::ProjectManager;
using application::PtzCameraDefinition;
namespace keys = application::input_settings;

namespace {

application::ProjectSettings settings()
{
    application::ProjectSettings s;
    s.name = QStringLiteral("Show");
    return s;
}

PtzCameraDefinition camera(const QString& name = QStringLiteral("Stage PTZ"))
{
    PtzCameraDefinition c;
    c.name = name;
    c.address = QStringLiteral("192.168.1.20");
    c.username = QStringLiteral("admin");
    return c;
}

InputDefinition ipCamera(const QString& url)
{
    return application::makeInputDefinition(
        InputType::IpCamera, QStringLiteral("PTZ video"),
        QJsonObject{{QLatin1String(keys::kUrl), url},
                    {QLatin1String(keys::kUsername), QStringLiteral("admin")}});
}

} // namespace

TEST(PtzCamera, Validation)
{
    const auto withId = [](PtzCameraDefinition c) {
        c.id = QUuid::createUuid();
        return c;
    };
    EXPECT_FALSE(application::validatePtzCamera(camera())); // no id
    EXPECT_TRUE(application::validatePtzCamera(withId(camera())));

    PtzCameraDefinition unnamed = camera(QString());
    EXPECT_FALSE(application::validatePtzCamera(unnamed));

    PtzCameraDefinition noAddress = camera();
    noAddress.address.clear();
    EXPECT_FALSE(application::validatePtzCamera(noAddress));

    // Credentials never go into the address.
    PtzCameraDefinition withCredentials = camera();
    withCredentials.address = QStringLiteral("admin:secret@192.168.1.20");
    EXPECT_FALSE(application::validatePtzCamera(withCredentials));

    PtzCameraDefinition tooFast = camera();
    tooFast.panTiltSpeed = 101;
    EXPECT_FALSE(application::validatePtzCamera(tooFast));
    PtzCameraDefinition stopped = camera();
    stopped.zoomSpeed = 0;
    EXPECT_FALSE(application::validatePtzCamera(stopped));

    PtzCameraDefinition withPort = camera();
    withPort.address = QStringLiteral("192.168.1.20:8000");
    EXPECT_TRUE(application::validatePtzCamera(withId(withPort)));

    EXPECT_EQ(application::ptzProtocolFromName(QStringLiteral("onvif")),
              application::PtzProtocol::Onvif);
    EXPECT_FALSE(application::ptzProtocolFromName(QStringLiteral("smoke-signals")).has_value());
}

TEST(PtzCamera, EndpointShowsHostAndPort)
{
    EXPECT_EQ(application::ptzCameraEndpoint(QStringLiteral("192.0.2.20")), QStringLiteral("192.0.2.20:80"));
    EXPECT_EQ(application::ptzCameraEndpoint(QStringLiteral(" 192.0.2.20:8080 ")), QStringLiteral("192.0.2.20:8080"));
    EXPECT_EQ(application::ptzCameraEndpoint(QStringLiteral("http://192.0.2.20/onvif/device_service")),
              QStringLiteral("192.0.2.20:80"));
    EXPECT_EQ(application::ptzCameraEndpoint(QStringLiteral("https://cam.example/onvif/device_service")),
              QStringLiteral("cam.example:443"));
    EXPECT_EQ(application::ptzCameraEndpoint(QStringLiteral("http://[2001:db8::5]:2020/onvif")),
              QStringLiteral("[2001:db8::5]:2020"));
    EXPECT_TRUE(application::ptzCameraEndpoint(QString()).isEmpty());
}

TEST(PtzCamera, PasswordAccountIsPerCamera)
{
    const QUuid a = QUuid::createUuid();
    const QUuid b = QUuid::createUuid();
    EXPECT_TRUE(application::ptzPasswordAccount(a).startsWith(QStringLiteral("ptz-password/")));
    EXPECT_NE(application::ptzPasswordAccount(a), application::ptzPasswordAccount(b));
    EXPECT_NE(application::ptzPasswordAccount(a), application::inputPasswordAccount(a));
}

TEST(PtzCameras, AreSavedAndReloadedWithTheirInputLink)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("show.flsproj"));
    std::vector<PtzCameraDefinition> saved;
    {
        ProjectManager manager;
        ASSERT_TRUE(manager.createProject(path, settings()));
        auto input = manager.addInput(ipCamera(QStringLiteral("rtsp://192.168.1.20:554/1")));
        ASSERT_TRUE(input);
        PtzCameraDefinition linked = camera();
        linked.inputId = input.value().id;
        linked.panTiltSpeed = 30;
        linked.zoomSpeed = 70;
        ASSERT_TRUE(manager.addPtzCamera(linked));
        ASSERT_TRUE(manager.addPtzCamera(camera(QStringLiteral("Wide"))));
        ASSERT_TRUE(manager.saveProject());
        saved = manager.currentProject()->ptzCameras;
    }
    ProjectManager reopened;
    ASSERT_TRUE(reopened.openProject(path));
    EXPECT_EQ(reopened.currentProject()->ptzCameras, saved);
    ASSERT_EQ(saved.size(), 2u);
    EXPECT_FALSE(saved.front().inputId.isNull());
    EXPECT_TRUE(saved.back().inputId.isNull());
}

TEST(PtzCameras, ChangesMarkTheProjectDirtyAndNotify)
{
    QTemporaryDir dir;
    ProjectManager manager;
    ASSERT_TRUE(manager.createProject(dir.filePath(QStringLiteral("show.flsproj")), settings()));
    QSignalSpy changed(&manager, &ProjectManager::ptzCamerasChanged);

    auto added = manager.addPtzCamera(camera(QStringLiteral("  Stage  ")));
    ASSERT_TRUE(added);
    EXPECT_EQ(added.value().name, QStringLiteral("Stage")); // trimmed
    EXPECT_FALSE(added.value().id.isNull());
    EXPECT_TRUE(manager.isDirty());
    EXPECT_EQ(changed.count(), 1);

    PtzCameraDefinition updated = added.value();
    updated.panTiltSpeed = 80;
    ASSERT_TRUE(manager.updatePtzCamera(updated));
    EXPECT_EQ(manager.findPtzCamera(updated.id)->panTiltSpeed, 80);
    EXPECT_EQ(changed.count(), 2);
    ASSERT_TRUE(manager.updatePtzCamera(updated)); // unchanged: no signal
    EXPECT_EQ(changed.count(), 2);

    // A link must name an input of the project.
    PtzCameraDefinition badLink = updated;
    badLink.inputId = QUuid::createUuid();
    EXPECT_FALSE(manager.updatePtzCamera(badLink));

    ASSERT_TRUE(manager.removePtzCamera(updated.id));
    EXPECT_EQ(manager.findPtzCamera(updated.id), nullptr);
    EXPECT_EQ(changed.count(), 3);
    EXPECT_FALSE(manager.removePtzCamera(updated.id));

    manager.closeProject();
    EXPECT_EQ(changed.count(), 4);
}

TEST(PtzCameras, RemovingTheLinkedInputKeepsTheCameraWithoutLink)
{
    QTemporaryDir dir;
    ProjectManager manager;
    ASSERT_TRUE(manager.createProject(dir.filePath(QStringLiteral("show.flsproj")), settings()));
    auto input = manager.addInput(ipCamera(QStringLiteral("rtsp://192.168.1.20/1")));
    ASSERT_TRUE(input);
    PtzCameraDefinition linked = camera();
    linked.inputId = input.value().id;
    auto added = manager.addPtzCamera(linked);
    ASSERT_TRUE(added);

    QSignalSpy changed(&manager, &ProjectManager::ptzCamerasChanged);
    ASSERT_TRUE(manager.removeInput(input.value().id));
    EXPECT_EQ(changed.count(), 1);
    const PtzCameraDefinition* kept = manager.findPtzCamera(added.value().id);
    ASSERT_NE(kept, nullptr);
    EXPECT_TRUE(kept->inputId.isNull());
}

TEST(PtzCameras, ExportedConfigurationHasNoPassword)
{
    application::Project project;
    project.id = QUuid::createUuid();
    project.settings = settings();
    project.ptzCameras.push_back(camera());
    const QJsonObject json = application::projectToJson(project);
    const QJsonArray cameras = json.value(QStringLiteral("ptz_cameras")).toArray();
    ASSERT_EQ(cameras.size(), 1);
    const QJsonObject exported = cameras.first().toObject();
    EXPECT_EQ(exported.value(QStringLiteral("address")).toString(), QStringLiteral("192.168.1.20"));
    EXPECT_EQ(exported.value(QStringLiteral("protocol")).toString(), QStringLiteral("onvif"));
    EXPECT_FALSE(exported.contains(QStringLiteral("password")));
    EXPECT_FALSE(QJsonDocument(json).toJson().contains("password"));
}

TEST(InputDefinitions, IpCameraNeedsAnRtspAddressWithoutCredentials)
{
    EXPECT_EQ(application::inputTypeName(InputType::IpCamera), QStringLiteral("ip_camera"));
    EXPECT_EQ(application::inputTypeFromName(QStringLiteral("ip_camera")), InputType::IpCamera);

    const InputDefinition valid = ipCamera(QStringLiteral("rtsp://192.168.1.20:554/stream1"));
    EXPECT_TRUE(application::validateInputDefinition(valid));
    EXPECT_TRUE(application::hasVideo(valid));
    EXPECT_TRUE(application::hasAudio(valid));
    EXPECT_FALSE(application::hasPlayback(valid));
    EXPECT_TRUE(application::canRecordIso(valid));
    EXPECT_TRUE(application::validateInputDefinition(ipCamera(QStringLiteral("rtsps://cam.local/live"))));

    EXPECT_FALSE(application::validateInputDefinition(ipCamera(QString())));
    EXPECT_FALSE(application::validateInputDefinition(ipCamera(QStringLiteral("http://192.168.1.20/"))));
    EXPECT_FALSE(application::validateInputDefinition(ipCamera(QStringLiteral("rtsp:///nohost"))));
    // A password in the URL would end up in the project file and the log.
    EXPECT_FALSE(application::validateInputDefinition(
        ipCamera(QStringLiteral("rtsp://admin:secret@192.168.1.20/stream1"))));
}
