#include "unigram/settings/message_formatting.h"

#include "iv/editor/iv_editor_clipboard_import.h"
#include "unigram/contracts/unigram_message_table.h"
#include "unigram/settings/general_settings.h"
#include "ui/text/text_utilities.h"

namespace Unigram::MessageFormatting {
namespace {

using Block = Iv::RichPage::Block;
using Kind = Iv::RichPage::BlockKind;

TextWithEntities Bold(TextWithEntities text) {
	if (!text.empty()) {
		text.entities.erase(ranges::remove_if(text.entities, [](const auto &entity) {
			return entity.type() == EntityType::Bold;
		}), text.entities.end());
		text.entities.push_back(EntityInText(
			EntityType::Bold, 0, int(text.text.size())));
	}
	return text;
}

Block Paragraph(TextWithEntities text) {
	auto block = Block();
	block.kind = Kind::Paragraph;
	block.text.text = std::move(text);
	return block;
}

QString Column(int index) {
	return General::Localized({
		{ u"ru"_q, u"Столбец "_q },
		{ u"en"_q, u"Column "_q },
	}) + QString::number(index + 1);
}

std::vector<Block> Table(const Block &table, bool inQuote) {
	auto result = std::vector<Block>();
	if (!table.text.text.empty()) result.push_back(Paragraph(Bold(table.text.text)));
	if (table.tableRows.empty()) return result;
	const auto &first = table.tableRows.front().cells;
	auto header = !first.empty() && ranges::all_of(first, [](const auto &cell) {
		return cell.header;
	});
	auto canGrid = !inQuote;
	auto spanned = false;
	auto rows = std::vector<std::vector<std::u16string>>();
	for (const auto &row : table.tableRows) {
		auto values = std::vector<std::u16string>();
		for (const auto &cell : row.cells) {
			spanned = spanned || cell.colspan > 1 || cell.rowspan > 1;
			canGrid = canGrid && cell.text.text.entities.empty();
			values.push_back(cell.text.text.text.toStdU16String());
		}
		rows.push_back(std::move(values));
	}
	if (canGrid && !spanned) {
		if (const auto grid = Premium::MessageTable::Grid(rows, header)) {
			auto block = Block();
			block.kind = Kind::Code;
			block.text.text = TextWithEntities::Simple(QString::fromStdU16String(*grid));
			result.push_back(std::move(block));
			return result;
		}
	}
	header = header && !spanned && table.tableRows.size() > 1;
	auto labelBudget = qint64(0);
	for (auto r = header ? 1 : 0; r < table.tableRows.size(); ++r) {
		for (auto c = 0; c < table.tableRows[r].cells.size(); ++c) {
			labelBudget += header && c < first.size()
				? first[c].text.text.text.size() : Column(c).size();
		}
	}
	const auto compact = labelBudget > 32768;
	auto cards = TextWithEntities();
	if (compact) {
		for (auto c = 0; c < first.size(); ++c) {
			if (c) cards.append(QChar('\n'));
			cards.append(QString::number(c + 1) + u": "_q);
			cards.append(Bold(header ? first[c].text.text
				: TextWithEntities::Simple(Column(c))));
		}
	}
	for (auto r = header ? 1 : 0; r < table.tableRows.size(); ++r) {
		if (!cards.empty()) cards.append(u"\n\n"_q);
		const auto &row = table.tableRows[r].cells;
		for (auto c = 0; c < row.size(); ++c) {
			if (c) cards.append(QChar('\n'));
			auto label = compact
				? TextWithEntities::Simple(QString::number(c + 1))
				: header && c < first.size()
				? first[c].text.text : TextWithEntities::Simple(Column(c));
			if (label.empty()) label = TextWithEntities::Simple(Column(c));
			label.append(u": "_q);
			cards.append(Bold(std::move(label)));
			auto value = row[c].text.text;
			if (value.empty()) value = TextWithEntities::Simple(u"—"_q);
			cards.append(c ? std::move(value) : Bold(std::move(value)));
		}
	}
	if (!cards.empty()) result.push_back(Paragraph(std::move(cards)));
	return result;
}

std::vector<Block> Prepare(const std::vector<Block> &blocks, bool inQuote = false);

void AppendListLine(TextWithEntities &to, const TextWithEntities &line, bool indent) {
	if (line.empty()) return;
	if (!to.empty()) to.append(QChar('\n'));
	if (!indent) {
		to.append(line);
		return;
	}
	auto start = 0;
	while (start < line.text.size()) {
		const auto end = line.text.indexOf(QChar('\n'), start);
		to.append(u"  "_q);
		to.append(Ui::Text::Mid(line, start, end < 0 ? -1 : end - start));
		if (end < 0) break;
		to.append(QChar('\n'));
		start = end + 1;
	}
}

Block List(const Block &list, bool inQuote) {
	auto result = TextWithEntities();
	auto counter = list.orderedList.start.value_or(
		list.orderedList.reversed ? int(list.listItems.size()) : 1);
	for (const auto &item : list.listItems) {
		const auto number = item.number.value.value_or(counter);
		auto marker = item.taskState == Iv::RichPage::TaskState::Checked ? u"☑"_q
			: item.taskState == Iv::RichPage::TaskState::Unchecked ? u"☐"_q
			: list.listKind == Iv::RichPage::ListKind::Bullet ? u"•"_q
			: item.number.num.value_or(QString::number(number));
		if (list.listKind == Iv::RichPage::ListKind::Ordered
			&& item.taskState == Iv::RichPage::TaskState::None
			&& !marker.endsWith(QChar('.')) && !marker.endsWith(QChar(')'))) {
			marker += QChar('.');
		}
		auto children = Prepare(item.blocks, inQuote);
		auto line = TextWithEntities::Simple(marker + u" "_q);
		if (!item.text.text.empty()) {
			line.append(item.text.text);
		} else if (!children.empty() && children.front().kind == Kind::Paragraph
			&& !item.blocks.empty() && item.blocks.front().kind != Kind::List) {
			line.append(children.front().text.text);
			children.erase(children.begin());
		}
		AppendListLine(result, line, false);
		for (const auto &child : children) {
			if (child.kind == Kind::Paragraph) {
				AppendListLine(result, child.text.text, true);
			} else {
				auto page = Iv::RichPage();
				page.blocks = { child };
				AppendListLine(result, Iv::FlattenRichPageToSimpleText(page), true);
			}
		}
		counter = number + (list.orderedList.reversed ? -1 : 1);
	}
	return Paragraph(std::move(result));
}

std::vector<Block> Prepare(const std::vector<Block> &blocks, bool inQuote) {
	auto result = std::vector<Block>();
	for (const auto &source : blocks) {
		if (source.kind == Kind::Table) {
			auto converted = Table(source, inQuote);
			result.insert(result.end(),
				std::make_move_iterator(converted.begin()),
				std::make_move_iterator(converted.end()));
			continue;
		}
		if (source.kind == Kind::List) {
			result.push_back(List(source, inQuote));
			continue;
		}
		auto block = source;
		block.blocks = Prepare(source.blocks, inQuote || source.kind == Kind::Quote);
		for (auto &item : block.listItems) item.blocks = Prepare(item.blocks, inQuote);
		if (block.kind == Kind::Heading) {
			block = Paragraph(Bold(block.text.text));
		} else if (block.kind == Kind::Divider) {
			block = Paragraph(TextWithEntities::Simple(u"──────────"_q));
		}
		result.push_back(std::move(block));
	}
	return result;
}

TextWithEntities ReadableText(const Iv::RichPage &page, bool inQuote = false) {
	auto result = TextWithEntities();
	for (const auto &block : page.blocks) {
		auto part = Iv::RichPage();
		part.blocks = { block };
		auto &prepared = part.blocks.front();
		if (prepared.kind == Kind::Quote
			&& (!prepared.blocks.empty() || !prepared.caption.text.empty())) {
			auto body = Iv::RichPage();
			if (!prepared.text.text.empty()) body.blocks.push_back(Paragraph(prepared.text.text));
			body.blocks.insert(body.blocks.end(), prepared.blocks.begin(), prepared.blocks.end());
			if (!prepared.caption.text.empty()) body.blocks.push_back(Paragraph(prepared.caption.text));
			prepared.text.text = ReadableText(body, true);
			prepared.blocks.clear();
			prepared.caption.text = {};
		}
		if (Iv::FlattenRichPageSummary(part, false).empty()) continue;
		auto text = Iv::FlattenRichPageToSimpleText(part);
		if (inQuote) {
			text.entities.erase(ranges::remove_if(text.entities, [](const auto &entity) {
				return entity.type() == EntityType::Pre || entity.type() == EntityType::Blockquote;
			}), text.entities.end());
		}
		if (!result.empty()) result.append(u"\n\n"_q);
		result.append(std::move(text));
	}
	return result;
}

} // namespace

std::optional<Iv::RichPage> ParseMarkdown(
		not_null<Main::Session*> session,
		const TextWithTags &text) {
	if (!text.tags.empty()) return std::nullopt;
	const auto limits = Iv::ResolveRichMessageLimits(session);
	auto imported = Iv::Editor::BlocksFromMarkdown(text.text, limits, 0);
	if (!imported || imported->truncated) return std::nullopt;
	auto page = Iv::RichPage();
	page.blocks = std::move(imported->blocks);
	if (Iv::ValidateRichMessage(page, limits)) {
		return std::nullopt;
	}
	auto ordinary = ToOrdinary(page);
	if (!ordinary || Iv::ValidateRichMessage(*ordinary, limits)) return std::nullopt;
	return ordinary;
}

TextWithEntities ToSimple(const Iv::RichPage &page) {
	auto converted = page;
	converted.blocks = Prepare(page.blocks);
	return ReadableText(converted);
}

std::optional<TextWithEntities> ToSimple(const Iv::RichPage &page, int lengthLimit) {
	auto text = ToSimple(page);
	return !text.empty() && text.text.size() <= lengthLimit
		? std::make_optional(std::move(text)) : std::nullopt;
}

std::optional<Iv::RichPage> ToOrdinary(const Iv::RichPage &page) {
	auto converted = page;
	converted.blocks = Prepare(page.blocks);
	if (!Iv::RichPageIsFlattenSafe(converted)) return std::nullopt;
	auto text = ReadableText(converted);
	return text.empty() ? std::nullopt
		: std::make_optional(Iv::SplitTextIntoRichPage(std::move(text)));
}

} // namespace Unigram::MessageFormatting
