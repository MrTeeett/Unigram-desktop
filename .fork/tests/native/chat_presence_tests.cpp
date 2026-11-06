#include "unigram/settings/chat_presence_color.h"

#include <cstdlib>
#include <iostream>

int main() {
	constexpr auto now = TimeId(1800000000);
	const auto green = QColor(10, 180, 90);
	const auto check = [&](Data::LastseenStatus status, bool enabled, QColor expected) {
		if (Unigram::Chats::LastSeenColor(status, now, green, enabled) != expected) {
			std::cerr << "Unexpected presence color at " << status.onlineTill() << '\n';
			std::exit(1);
		}
	};
	for (const auto enabled : { false, true }) {
		check(Data::LastseenStatus::OnlineTill(now + 1), enabled, green);
		check(Data::LastseenStatus::OnlineTill(now + 1, true), enabled, green);
		check(Data::LastseenStatus::OnlineTill(now - 1, true), enabled, {});
		check(Data::LastseenStatus::Recently(), enabled, {});
		check(Data::LastseenStatus::WithinWeek(), enabled, {});
		check(Data::LastseenStatus::WithinMonth(), enabled, {});
		check(Data::LastseenStatus::LongAgo(), enabled, {});
		check({}, enabled, {});
	}
	for (const auto elapsed : { 0, 899, 900, 1799, 1800, 3599, 3600 }) {
		check(Data::LastseenStatus::OnlineTill(now - elapsed), false, {});
	}
	check(Data::LastseenStatus::OnlineTill(now), true, QColor(234, 234, 30));
	check(Data::LastseenStatus::OnlineTill(now - 899), true, QColor(234, 234, 30));
	check(Data::LastseenStatus::OnlineTill(now - 900), true, QColor(234, 132, 30));
	check(Data::LastseenStatus::OnlineTill(now - 1799), true, QColor(234, 132, 30));
	check(Data::LastseenStatus::OnlineTill(now - 1800), true, QColor(234, 30, 30));
	check(Data::LastseenStatus::OnlineTill(now - 3599), true, QColor(234, 30, 30));
	check(Data::LastseenStatus::OnlineTill(now - 3600), true, {});
	std::cout << "Presence boundaries and hidden statuses passed.\n";
}
