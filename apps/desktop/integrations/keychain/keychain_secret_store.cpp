#include "keychain/keychain_secret_store.h"

#include <qt6keychain/keychain.h>

namespace fusion::keychain {

namespace {

constexpr auto kModule = "keychain";

core::Error keychainError(const QKeychain::Job& job, const QString& action)
{
    // The job's text describes the platform failure; it never contains the secret.
    return core::makeError(core::ErrorCode::IoError, kModule,
                           QStringLiteral("%1: %2").arg(action, job.errorString()),
                           QStringLiteral("Check that the system keychain is unlocked and that "
                                          "Fusion Live Studio may use it."));
}

} // namespace

KeychainSecretStore::KeychainSecretStore(QString service, QObject* parent)
    : QObject(parent), m_service(std::move(service))
{
}

void KeychainSecretStore::readSecret(const QString& account, ReadCallback done)
{
    auto* job = new QKeychain::ReadPasswordJob(m_service, this);
    job->setAutoDelete(true);
    job->setKey(account);
    connect(job, &QKeychain::Job::finished, this, [done = std::move(done)](QKeychain::Job* finished) {
        auto* read = static_cast<QKeychain::ReadPasswordJob*>(finished);
        if (read->error() == QKeychain::NoError) {
            done(read->textData());
        } else if (read->error() == QKeychain::EntryNotFound) {
            done(QString());
        } else {
            done(keychainError(*read, QStringLiteral("Cannot read from the system keychain")));
        }
    });
    job->start();
}

void KeychainSecretStore::writeSecret(const QString& account, const QString& secret,
                                      DoneCallback done)
{
    QKeychain::Job* job = nullptr;
    if (secret.isEmpty()) {
        auto* remove = new QKeychain::DeletePasswordJob(m_service, this);
        remove->setKey(account);
        job = remove;
    } else {
        auto* write = new QKeychain::WritePasswordJob(m_service, this);
        write->setKey(account);
        write->setTextData(secret);
        job = write;
    }
    job->setAutoDelete(true);
    const bool removing = secret.isEmpty();
    connect(job, &QKeychain::Job::finished, this,
            [done = std::move(done), removing](QKeychain::Job* finished) {
                if (finished->error() == QKeychain::NoError ||
                    (removing && finished->error() == QKeychain::EntryNotFound)) {
                    done({});
                } else {
                    done(keychainError(*finished, QStringLiteral("Cannot save to the system keychain")));
                }
            });
    job->start();
}

} // namespace fusion::keychain
