#include "core/update_unigram.h"

#include <QtCore/QFile>
#include <cassert>

int main(int argc, char **argv) {
	using namespace Unigram::Updates;
	const auto target = QStringLiteral("linux-x64");
	const auto json = QByteArrayLiteral(R"({"build":7006001,"version":"7.6.1","native":true,"portable":"Unigram.tar.xz","target":"linux-x64","channel":"stable","storage":"release"})");
	const auto stable = Parse(json, false, target);
	assert(stable && stable->build == 7006001);
	assert(stable->package.toString() == QStringLiteral("https://github.com/MrTeeett/Unigram-desktop/releases/latest/download/td-update-linux-x64-7006001"));
	assert(stable->portable.fileName() == QStringLiteral("Unigram.tar.xz"));
	assert(Allowed(stable->package));
	assert(Allowed(ManifestUrl(true, target)));
	assert(Allowed(QUrl(QStringLiteral("https://release-assets.githubusercontent.com/asset?sig=token"))));
	assert(!Allowed(QUrl(QStringLiteral("http://github.com/MrTeeett/Unigram-desktop/releases/latest/"))));
	assert(!Allowed(QUrl(QStringLiteral("https://example.net/file"))));
	assert(!Allowed(QUrl(QStringLiteral("https://github.com/another/project/releases/a"))));
	const auto beta = QByteArray(json).replace("stable", "dev");
	const auto dev = Parse(beta, true, target);
	assert(dev && dev->package.path().endsWith(QStringLiteral("/download/dev/td-update-linux-x64-7006001-beta")));
	const auto branch = Parse(QByteArray(beta).replace("release", "branch"), true, target);
	assert(branch && branch->package.host() == QStringLiteral("raw.githubusercontent.com"));
	assert(!Parse(json, true, target));
	assert(!Parse(json, false, QStringLiteral("win-x64")));
	assert(!Parse(QByteArray(json).replace("release", "branch"), false, target));
	assert(!Parse(QByteArray(json).replace("7006001", "3.7"), false, target));
	assert(!Parse(QByteArray(json).replace("Unigram", "../Unigram"), false, target));
	assert(!Parse(QByteArray(json).replace("7006001", "1000000000"), false, target));
	assert(!Parse(json + QByteArray(MaxMetadata, ' '), false, target));
	for (int i = 1; i < argc; ++i) {
		QFile file(QString::fromLocal8Bit(argv[i]));
		assert(file.open(QIODevice::ReadOnly));
		const auto result = Parse(file.readAll(), i == 2, target);
		assert(result && !result->package.isEmpty() && result->build == 7006001);
	}
}
