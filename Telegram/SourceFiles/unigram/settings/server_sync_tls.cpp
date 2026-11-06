#include "unigram/settings/server_sync_tls.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtNetwork/QSslCertificate>
#include <algorithm>
#include <openssl/x509.h>

namespace Unigram::ServerSync {

QString CertificateError(
		const QSslCertificate &certificate,
		const QString &pin) {
	const auto now = QDateTime::currentDateTimeUtc();
	if (certificate.isNull()
		|| now < certificate.effectiveDate()
		|| now >= certificate.expiryDate()) {
		return u"unavailable"_q;
	}
	const auto der = certificate.toDer();
	const auto begin = reinterpret_cast<const unsigned char*>(der.constData());
	auto cursor = begin;
	const auto parsed = d2i_X509(nullptr, &cursor, der.size());
	if (!parsed) return u"unavailable"_q;
	const auto publicKey = X509_get_X509_PUBKEY(parsed);
	const auto length = publicKey ? i2d_X509_PUBKEY(publicKey, nullptr) : 0;
	auto encoded = QByteArray(std::max(length, 0), '\0');
	auto output = reinterpret_cast<unsigned char*>(encoded.data());
	const auto written = length > 0 ? i2d_X509_PUBKEY(publicKey, &output) : 0;
	X509_free(parsed);
	if (written != length || length <= 0 || cursor != begin + der.size()) {
		return u"unavailable"_q;
	}
	const auto actual = QCryptographicHash::hash(
		encoded,
		QCryptographicHash::Sha256).toHex();
	return QString::fromLatin1(actual) == pin
		? QString()
		: u"tls_pin_mismatch"_q;
}

} // namespace Unigram::ServerSync
