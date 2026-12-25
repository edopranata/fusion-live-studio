#pragma once

#include "core/result.h"

#include <QByteArray>

namespace fusion::guest {

// A self-signed certificate (ECDSA P-256, SHA-256, valid for a year) followed by its private
// key, in PEM: the guest server's certificate. Made with OpenSSL; a build without it
// (FUSION_HAS_OPENSSL) reports that it cannot make one.
[[nodiscard]] core::Result<QByteArray> makeSelfSignedPem();

} // namespace fusion::guest
