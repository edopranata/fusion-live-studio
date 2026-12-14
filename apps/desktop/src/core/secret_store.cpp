#include "core/secret_store.h"

namespace fusion::core {

void MemorySecretStore::readSecret(const QString& account, ReadCallback done)
{
    done(m_secrets.value(account));
}

void MemorySecretStore::writeSecret(const QString& account, const QString& secret,
                                    DoneCallback done)
{
    if (secret.isEmpty()) {
        m_secrets.remove(account);
    } else {
        m_secrets.insert(account, secret);
    }
    done({});
}

} // namespace fusion::core
