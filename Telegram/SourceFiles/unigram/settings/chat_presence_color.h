#pragma once

#include "base/basic_types.h"
#include "data/data_lastseen_status.h"
#include <QtGui/QColor>

namespace Unigram::Chats {

[[nodiscard]] inline QColor LastSeenColor(
		Data::LastseenStatus status,
		TimeId now,
		QColor online,
		bool extended) {
	if (status.isOnline(now)) {
		return online;
	} else if (!extended || status.isHidden()) {
		return {};
	}
	const auto elapsed = int64(now) - status.onlineTill();
	return (elapsed < 15 * 60) ? QColor(234, 234, 30)
		: (elapsed < 30 * 60) ? QColor(234, 132, 30)
		: (elapsed < 60 * 60) ? QColor(234, 30, 30)
		: QColor();
}

} // namespace Unigram::Chats
