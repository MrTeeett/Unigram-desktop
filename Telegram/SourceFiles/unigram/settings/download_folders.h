#pragma once

#include "data/data_file_origin.h"

namespace Main { class Session; }

namespace Unigram::General {
[[nodiscard]] QString DownloadDirectory(
	not_null<Main::Session*> session,
	const Data::FileOrigin &origin,
	const QString &base = QString());
} // namespace Unigram::General
