#include "unigram/profile/working_directory.h"

#include <QtCore/QDir>
#include <QtCore/QStandardPaths>

namespace Unigram::Profile {

QString DefaultWorkingDirectory() {
	const auto root = QStandardPaths::writableLocation(
		QStandardPaths::GenericDataLocation);
	if (root.isEmpty()) return {};
	return QDir(root).absoluteFilePath(u"UnigramDesktop"_q) + '/';
}

} // namespace Unigram::Profile
