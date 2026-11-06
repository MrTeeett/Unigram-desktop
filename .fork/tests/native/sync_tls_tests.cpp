#include "unigram/settings/server_sync_tls.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtNetwork/QSslCertificate>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/x509.h>
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace {

void Check(bool ok, const char *name) {
	if (!ok) {
		std::fprintf(stderr, "FAILED: %s\n", name);
		std::exit(1);
	}
}

auto Key() {
	const auto context = std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)>(
		EVP_PKEY_CTX_new_id(EVP_PKEY_EC, nullptr),
		EVP_PKEY_CTX_free);
	Check(context != nullptr, "create test key context");
	Check(EVP_PKEY_keygen_init(context.get()) == 1, "initialize test key");
	Check(EVP_PKEY_CTX_set_ec_paramgen_curve_nid(
		context.get(), NID_X9_62_prime256v1) == 1, "set test key curve");
	auto key = static_cast<EVP_PKEY*>(nullptr);
	Check(EVP_PKEY_keygen(context.get(), &key) == 1, "generate test key");
	return std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>(key, EVP_PKEY_free);
}

QString Pin(EVP_PKEY *key) {
	const auto size = i2d_PUBKEY(key, nullptr);
	Check(size > 0, "size test public key");
	auto der = QByteArray(size, '\0');
	auto cursor = reinterpret_cast<unsigned char*>(der.data());
	Check(i2d_PUBKEY(key, &cursor) == size, "encode test public key");
	return QString::fromLatin1(QCryptographicHash::hash(
		der, QCryptographicHash::Sha256).toHex());
}

QSslCertificate Certificate(EVP_PKEY *key, int serial, long before, long after) {
	const auto certificate = std::unique_ptr<X509, decltype(&X509_free)>(
		X509_new(), X509_free);
	Check(certificate != nullptr, "create test certificate");
	Check(X509_set_version(certificate.get(), 2) == 1, "set certificate version");
	Check(ASN1_INTEGER_set(X509_get_serialNumber(certificate.get()), serial) == 1,
		"set certificate serial");
	Check(X509_gmtime_adj(X509_getm_notBefore(certificate.get()), before) != nullptr,
		"set certificate start");
	Check(X509_gmtime_adj(X509_getm_notAfter(certificate.get()), after) != nullptr,
		"set certificate expiry");
	Check(X509_set_pubkey(certificate.get(), key) == 1, "set certificate key");
	const auto name = X509_get_subject_name(certificate.get());
	Check(X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
		reinterpret_cast<const unsigned char*>("Unigram Sync test"), -1, -1, 0) == 1,
		"set certificate name");
	Check(X509_set_issuer_name(certificate.get(), name) == 1, "self-sign certificate");
	Check(X509_sign(certificate.get(), key, EVP_sha256()) > 0, "sign certificate");
	const auto size = i2d_X509(certificate.get(), nullptr);
	Check(size > 0, "size test certificate");
	auto der = QByteArray(size, '\0');
	auto cursor = reinterpret_cast<unsigned char*>(der.data());
	Check(i2d_X509(certificate.get(), &cursor) == size, "encode test certificate");
	return QSslCertificate(der, QSsl::Der);
}

} // namespace

int main(int argc, char **argv) {
	const auto application = QCoreApplication(argc, argv);
	const auto key = Key();
	const auto pin = Pin(key.get());
	const auto original = Certificate(key.get(), 1, -3600, 3600);
	Check(Unigram::ServerSync::CertificateError(original, pin).isEmpty(),
		"accept the pinned self-signed certificate");
	const auto renewed = Certificate(key.get(), 2, -1800, 7200);
	Check(original.toDer() != renewed.toDer(), "renewal changes certificate bytes");
	Check(Unigram::ServerSync::CertificateError(renewed, pin).isEmpty(),
		"renewal retaining the server key preserves trust");
	const auto replacement = Key();
	const auto reinstalled = Certificate(replacement.get(), 3, -3600, 3600);
	Check(Unigram::ServerSync::CertificateError(reinstalled, pin) == u"tls_pin_mismatch"_q,
		"report a replaced server key distinctly instead of a generic availability error");
	Check(Unigram::ServerSync::CertificateError(reinstalled, Pin(replacement.get())).isEmpty(),
		"accept the new key after trusted reenrollment");
	Check(!Unigram::ServerSync::CertificateError(
		Certificate(key.get(), 4, -7200, -3600), pin).isEmpty(),
		"reject an expired certificate even when the key is pinned");
	Check(!Unigram::ServerSync::CertificateError(
		Certificate(key.get(), 5, 3600, 7200), pin).isEmpty(),
		"reject a certificate that is not yet valid");
	Check(!Unigram::ServerSync::CertificateError(QSslCertificate(), pin).isEmpty(),
		"reject an absent peer certificate");
	std::puts("sync TLS: PASS");
}
