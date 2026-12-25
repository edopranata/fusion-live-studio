#include "single_instance.h"

#include <QCryptographicHash>
#include <QFileOpenEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>

#include <utility>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fusion::ui {

namespace {

constexpr auto kProjectKey = "project";
constexpr int kMaxMessageBytes = 64 * 1024;

} // namespace

SingleInstance::SingleInstance(QString name, QObject* parent) : QObject(parent), m_name(std::move(name))
{
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, [this]() {
        while (QLocalSocket* socket = m_server.nextPendingConnection()) {
            connect(socket, &QLocalSocket::readyRead, this, [this, socket]() { readMessage(socket); });
            connect(socket, &QLocalSocket::disconnected, this, [this, socket]() {
                m_pending.remove(socket);
                socket->deleteLater();
            });
        }
    });
}

SingleInstance::~SingleInstance()
{
    // The server's sockets (its children) go after the members: none may call back here.
    for (QLocalSocket* socket : m_server.findChildren<QLocalSocket*>()) {
        disconnect(socket, nullptr, this, nullptr);
    }
}

QString SingleInstance::nameFor(const QString& dataFolder)
{
    const QByteArray hash = QCryptographicHash::hash(dataFolder.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QStringLiteral("FusionLiveStudio-") + QString::fromLatin1(hash.left(24));
}

bool SingleInstance::handOver(const QString& projectPath, int timeoutMs)
{
    QLocalSocket socket;
    socket.connectToServer(m_name);
    if (!socket.waitForConnected(timeoutMs)) {
        return false;
    }
#if defined(Q_OS_WIN)
    // Windows lets only the application in front bring another one to the front: this one
    // was just started by the user, so it may pass that on.
    AllowSetForegroundWindow(ASFW_ANY);
#endif
    const QByteArray message =
        QJsonDocument(QJsonObject{{QLatin1String(kProjectKey), projectPath}}).toJson(QJsonDocument::Compact) + '\n';
    socket.write(message);
    socket.waitForBytesWritten(timeoutMs);
    // The reply tells that the message arrived; without one the other application is
    // there all the same (busy), so this one ends anyway.
    socket.waitForReadyRead(timeoutMs);
    socket.disconnectFromServer();
    return true;
}

bool SingleInstance::listen()
{
    if (m_server.listen(m_name)) {
        return true;
    }
    // A socket left behind by an application that crashed (nobody answered handOver).
    if (m_server.serverError() == QAbstractSocket::AddressInUseError) {
        QLocalServer::removeServer(m_name);
        return m_server.listen(m_name);
    }
    return false;
}

bool SingleInstance::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::FileOpen) {
        const QString file = static_cast<QFileOpenEvent*>(event)->file();
        if (!file.isEmpty()) {
            emit activationRequested(file);
            return true;
        }
    }
    return QObject::eventFilter(watched, event);
}

void SingleInstance::readMessage(QLocalSocket* socket)
{
    QByteArray& pending = m_pending[socket];
    pending += socket->readAll();
    const qsizetype end = pending.indexOf('\n');
    if (end < 0) {
        if (pending.size() > kMaxMessageBytes) {
            socket->abort();
        }
        return;
    }
    const QJsonObject message = QJsonDocument::fromJson(pending.left(end)).object();
    m_pending.remove(socket);
    socket->write("ok\n");
    socket->flush();
    emit activationRequested(message.value(QLatin1String(kProjectKey)).toString());
}

} // namespace fusion::ui
