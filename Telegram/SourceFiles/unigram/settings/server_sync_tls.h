#pragma once

#include <QtCore/QString>

class QSslCertificate;

namespace Unigram::ServerSync {

[[nodiscard]] QString CertificateError(
	const QSslCertificate &certificate,
	const QString &pin);

} // namespace Unigram::ServerSync
