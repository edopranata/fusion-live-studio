#pragma once

#include "core/secret_store.h"

#include <QObject>
#include <QString>

namespace fusion::keychain {

// SecretStore on the operating system's credential store through QtKeychain: macOS
// Keychain, Windows Credential Manager, Linux Secret Service (or KWallet). Entries are
// stored under the service name, with the account as key.
class KeychainSecretStore final : public QObject, public core::SecretStore {
    Q_OBJECT

public:
    explicit KeychainSecretStore(QString service, QObject* parent = nullptr);

    void readSecret(const QString& account, ReadCallback done) override;
    void writeSecret(const QString& account, const QString& secret, DoneCallback done) override;
    [[nodiscard]] bool isPersistent() const override { return true; }

private:
    QString m_service;
};

} // namespace fusion::keychain
