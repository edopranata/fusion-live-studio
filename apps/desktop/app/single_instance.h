#pragma once

#include <QHash>
#include <QLocalServer>
#include <QObject>
#include <QString>

class QLocalSocket;

namespace fusion::ui {

// One running application per user and data folder: a second start hands its project file
// (if any) to the running one, which comes to the front, and ends. Over a local socket
// (a named pipe on Windows), only for the same user.
class SingleInstance : public QObject {
    Q_OBJECT

public:
    explicit SingleInstance(QString name, QObject* parent = nullptr);
    ~SingleInstance() override;
    SingleInstance(const SingleInstance&) = delete;
    SingleInstance& operator=(const SingleInstance&) = delete;

    // A name for the data folder (the user's application data): another folder, as tests
    // and the endurance run use, is another application.
    [[nodiscard]] static QString nameFor(const QString& dataFolder);

    // True when an application already runs: it got projectPath (may be empty) and shows
    // itself; this one should end.
    [[nodiscard]] bool handOver(const QString& projectPath, int timeoutMs = 2000);

    // Becomes the running application. False when the name cannot be taken (the
    // application then runs without it).
    bool listen();
    [[nodiscard]] QString errorString() const { return m_server.errorString(); }

    // macOS opens a project file given to the running application (Finder, Dock) with a
    // file open event: handled as a start that hands that file over.
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    // Another start asked this one to come to the front, opening projectPath if not empty.
    void activationRequested(const QString& projectPath);

private:
    void readMessage(QLocalSocket* socket);

    QString m_name;
    QLocalServer m_server;
    QHash<QLocalSocket*, QByteArray> m_pending; // what each socket sent so far
};

} // namespace fusion::ui
