#include "guest/self_signed_certificate.h"

#include <QCoreApplication>

#if FUSION_HAS_OPENSSL
#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <memory>
#endif

namespace fusion::guest {

namespace {

constexpr auto kModule = "guest";

QString tr(const char* text)
{
    return QCoreApplication::translate("fusion::guest::SelfSignedCertificate", text);
}

core::Error certificateError(const QString& step)
{
    return core::makeError(core::ErrorCode::Unknown, QString::fromLatin1(kModule),
                           tr("The certificate of the guest server could not be made (%1).").arg(step));
}

} // namespace

core::Result<QByteArray> makeSelfSignedPem()
{
#if FUSION_HAS_OPENSSL
    const std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(EVP_EC_gen("P-256"), &EVP_PKEY_free);
    if (!key) {
        return certificateError(QStringLiteral("key"));
    }
    const std::unique_ptr<X509, decltype(&X509_free)> certificate(X509_new(), &X509_free);
    if (!certificate || X509_set_version(certificate.get(), 2) != 1) {
        return certificateError(QStringLiteral("certificate"));
    }
    // A random serial number: browsers remember exceptions per certificate.
    unsigned char serial[16];
    if (RAND_bytes(serial, sizeof(serial)) != 1) {
        return certificateError(QStringLiteral("serial number"));
    }
    serial[0] &= 0x7f; // positive
    const std::unique_ptr<BIGNUM, decltype(&BN_free)> number(BN_bin2bn(serial, sizeof(serial), nullptr), &BN_free);
    if (!number || !BN_to_ASN1_INTEGER(number.get(), X509_get_serialNumber(certificate.get()))) {
        return certificateError(QStringLiteral("serial number"));
    }
    constexpr long kYear = 365L * 24 * 3600;
    X509_gmtime_adj(X509_getm_notBefore(certificate.get()), -3600); // a clock a little behind
    X509_gmtime_adj(X509_getm_notAfter(certificate.get()), kYear);
    const std::unique_ptr<X509_NAME, decltype(&X509_NAME_free)> name(X509_NAME_new(), &X509_NAME_free);
    if (!name ||
        X509_NAME_add_entry_by_txt(name.get(), "CN", MBSTRING_ASC,
                                   reinterpret_cast<const unsigned char*>("Fusion Live Studio guest server"), -1, -1,
                                   0) != 1 ||
        X509_set_subject_name(certificate.get(), name.get()) != 1 ||
        X509_set_issuer_name(certificate.get(), name.get()) != 1) {
        return certificateError(QStringLiteral("name"));
    }
    if (X509_set_pubkey(certificate.get(), key.get()) != 1 ||
        X509_sign(certificate.get(), key.get(), EVP_sha256()) <= 0) {
        return certificateError(QStringLiteral("signature"));
    }
    const std::unique_ptr<BIO, decltype(&BIO_free)> out(BIO_new(BIO_s_mem()), &BIO_free);
    if (!out || PEM_write_bio_X509(out.get(), certificate.get()) != 1 ||
        PEM_write_bio_PrivateKey(out.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr) != 1) {
        return certificateError(QStringLiteral("PEM"));
    }
    char* data = nullptr;
    const long size = BIO_get_mem_data(out.get(), &data);
    return QByteArray(data, static_cast<qsizetype>(size));
#else
    return core::makeError(core::ErrorCode::NotFound, QString::fromLatin1(kModule),
                           tr("This build of Fusion Live Studio cannot make the certificate of the guest server (built without OpenSSL)."));
#endif
}

} // namespace fusion::guest
