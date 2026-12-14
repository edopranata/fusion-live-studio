#pragma once

#include "core/result.h"

#include <QHash>
#include <QString>

#include <functional>

namespace fusion::core {

// Storage for secrets such as stream keys. The production implementation is the
// operating system's credential store (macOS Keychain, Windows Credential Manager, Linux
// Secret Service); secrets never go to the project file, the settings or the log.
//
// Operations are asynchronous because the platform store may ask the user for permission.
// Callbacks run on the thread that called the operation (the UI thread), possibly before
// the call returns.
class SecretStore {
public:
    using ReadCallback = std::function<void(Result<QString>)>; // empty string: no secret
    using DoneCallback = std::function<void(Result<void>)>;

    virtual ~SecretStore() = default;

    virtual void readSecret(const QString& account, ReadCallback done) = 0;
    // An empty secret removes the entry.
    virtual void writeSecret(const QString& account, const QString& secret, DoneCallback done) = 0;

    // False when secrets only live for this session (no credential store available).
    [[nodiscard]] virtual bool isPersistent() const = 0;
};

// Keeps secrets in memory for the lifetime of the object. Used by tests and when no
// credential store is available.
class MemorySecretStore final : public SecretStore {
public:
    void readSecret(const QString& account, ReadCallback done) override;
    void writeSecret(const QString& account, const QString& secret, DoneCallback done) override;
    [[nodiscard]] bool isPersistent() const override { return false; }

private:
    QHash<QString, QString> m_secrets;
};

} // namespace fusion::core
