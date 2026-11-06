#include "unigram/settings/message_formatting.cpp"
#include "native_simple_text.h"
#include "native_input_tags.h"
#include "message_report.h"
#include "iv/markdown/iv_markdown_prepare_serialize.h"

#include <cstdio>
#include <cstdlib>

namespace Unigram::General {
QString Localized(const QJsonObject &labels) {
	return labels[u"en"_q].toString();
}
} // namespace Unigram::General

namespace base::assertion {
void log(const char *message, const char *, int) {
	std::fprintf(stderr, "%s\n", message);
}
} // namespace base::assertion

namespace Iv::Markdown {
std::optional<InlineTextObjectEntity> ParseInlineTextObjectEntity(QStringView) {
	std::abort();
}
QString SerializeInlineTextObjectEntity(const InlineTextObjectEntity &) {
	std::abort();
}
QString InlineFormulaCopySource(const QString &) {
	std::abort();
}
QString NormalizeFragmentId(QString) {
	std::abort();
}
} // namespace Iv::Markdown

namespace Iv {
TextWithEntities FlattenRichPageToSimpleText(const RichPage &page) {
	auto result = TextWithEntities();
	for (const auto &block : page.blocks) {
		auto text = block.text.text;
		if (block.kind == RichPage::BlockKind::Quote) {
			auto children = RichPage();
			children.blocks = block.blocks;
			if (!children.blocks.empty()) text.append(FlattenRichPageToSimpleText(children));
			AppendSimpleBlock(&result, std::move(text), EntityType::Blockquote);
		} else if (block.kind == RichPage::BlockKind::Code) {
			AppendSimpleBlock(&result, std::move(text), EntityType::Pre, block.language);
		} else if (block.kind == RichPage::BlockKind::Paragraph) {
			AppendSimpleBlock(&result, std::move(text));
		} else {
			std::fputs("Unexpected block at the native serializer boundary\n", stderr);
			std::abort();
		}
	}
	return result;
}
TextWithEntities FlattenRichPageSummary(const RichPage &page, bool) {
	return FlattenRichPageToSimpleText(page);
}
bool RichPageIsFlattenSafe(const RichPage &page) {
	return ranges::all_of(page.blocks, [](const auto &block) {
		return block.kind == RichPage::BlockKind::Paragraph
			|| block.kind == RichPage::BlockKind::Code
			|| block.kind == RichPage::BlockKind::Quote;
	});
}
} // namespace Iv

namespace {

using Block = Iv::RichPage::Block;
using Kind = Iv::RichPage::BlockKind;

void Require(bool condition, const char *message) {
	if (!condition) {
		std::fprintf(stderr, "FAIL: %s\n", message);
		std::exit(1);
	}
}

Iv::RichPage::TableRow Row(QStringList values, bool header = false) {
	auto result = Iv::RichPage::TableRow();
	for (const auto &value : values) {
		auto cell = Iv::RichPage::TableCell();
		cell.header = header;
		cell.text.text = TextWithEntities::Simple(value);
		result.cells.push_back(std::move(cell));
	}
	return result;
}

} // namespace

int main() {
	auto table = Block();
	table.kind = Kind::Table;
	table.tableRows = {
		Row({ u"Name"_q, u"Qty"_q }, true),
		Row({ u"Long"_q, u"12"_q }),
		Row({ u"A"_q, u"2"_q }),
	};
	const auto small = Unigram::MessageFormatting::Prepare({ table });
	Require(small.size() == 1 && small[0].kind == Kind::Code,
		"small table must become a native preformatted block");
	Require(small[0].text.text.text == u"Name | Qty\n-----+----\nLong | 12\nA    | 2"_q,
		"small table column alignment or values changed");
	Require(table.tableRows.size() == 3 && table.tableRows[0].cells[0].header,
		"conversion mutated the editable table");

	table.tableRows = {
		Row({ u"Направление"_q, u"Выручка"_q, u"План"_q, u"Отклонение"_q, u"Ответственный"_q }, true),
		Row({ u"Розница"_q, u"1 240 000 ₽"_q, u"1 100 000 ₽"_q, u"+12,7%"_q, u"Иванова"_q }),
		Row({ u"Опт"_q, u"3 480 000 ₽"_q, u"3 500 000 ₽"_q, u"−0,6%"_q, u"Петров"_q }),
	};
	const auto cards = Unigram::MessageFormatting::Prepare({ table });
	Require(cards.size() == 1 && cards[0].kind == Kind::Paragraph,
		"wide table must become cards");
	Require(cards[0].text.text.text ==
		u"Направление: Розница\nВыручка: 1 240 000 ₽\nПлан: 1 100 000 ₽\nОтклонение: +12,7%\nОтветственный: Иванова\n\nНаправление: Опт\nВыручка: 3 480 000 ₽\nПлан: 3 500 000 ₽\nОтклонение: −0,6%\nОтветственный: Петров"_q,
		"wide table lost or reassigned a value");

	table.tableRows = { Row({ u"Name"_q, u"URL"_q }, true), Row({ u"🧑‍💻"_q, u"😀 аналитика"_q }) };
	table.tableRows[1].cells[1].text.text.entities.push_back(EntityInText(
		EntityType::CustomUrl, 3, 9, u"https://example.com/dashboard"_q));
	const auto linked = Unigram::MessageFormatting::Prepare({ table });
	const auto &text = linked[0].text.text;
	Require(linked[0].kind == Kind::Paragraph, "emoji or links must use cards");
	const auto link = ranges::find(text.entities, EntityType::CustomUrl, &EntityInText::type);
	Require(link != text.entities.end()
		&& link->offset() == text.text.indexOf(u"аналитика"_q)
		&& link->length() == 9
		&& link->data() == u"https://example.com/dashboard"_q,
		"link or UTF-16 offsets were lost after an emoji");

	auto heading = Block();
	heading.kind = Kind::Heading;
	heading.text.text = TextWithEntities::Simple(u"😀 Heading"_q);
	heading.text.text.entities.push_back(EntityInText(EntityType::Bold, 3, 7));
	const auto title = Unigram::MessageFormatting::Prepare({ heading });
	Require(title[0].kind == Kind::Paragraph
		&& title[0].text.text.text == u"😀 Heading"_q
		&& title[0].text.text.entities.size() == 1
		&& title[0].text.text.entities[0].length() == 10,
		"heading formatting duplicated entities or used codepoint offsets");

	table.tableRows[0].cells[0].colspan = 2;
	const auto merged = Unigram::MessageFormatting::Prepare({ table });
	Require(merged[0].kind == Kind::Paragraph
		&& merged[0].text.text.text.contains(u"Name"_q)
		&& merged[0].text.text.text.contains(u"аналитика"_q),
		"merged table cells were dropped");

	auto quote = Block();
	quote.kind = Kind::Quote;
	table.tableRows = { Row({ u"A"_q, u"B"_q }, true), Row({ u"1"_q, u"2"_q }) };
	quote.blocks = { table };
	const auto quoted = Unigram::MessageFormatting::Prepare({ quote });
	Require(quoted[0].kind == Kind::Quote
		&& quoted[0].blocks[0].kind == Kind::Paragraph
		&& quoted[0].blocks[0].text.text.text == u"A: 1\nB: 2"_q,
		"quoted table must retain values without nesting a pre entity");

	table.tableRows = { Row({ QString(500, QChar('H')), u"Value"_q }, true) };
	for (auto i = 0; i < 200; ++i) table.tableRows.push_back(Row({ u"a"_q, QString::number(i) }));
	const auto compact = Unigram::MessageFormatting::Prepare({ table });
	Require(compact[0].text.text.text.size() < 5000
		&& compact[0].text.text.text.count(QString(500, QChar('H'))) == 1
		&& compact[0].text.text.text.contains(u"2: 199"_q),
		"repeated long headers caused unbounded expansion or lost rows");

	auto childList = Block();
	childList.kind = Kind::List;
	auto childItem = Iv::RichPage::ListItem();
	childItem.text.text = TextWithEntities::Simple(u"Nested"_q);
	childList.listItems = { childItem };
	auto parentList = Block();
	parentList.kind = Kind::List;
	auto parentItem = Iv::RichPage::ListItem();
	parentItem.text.text = TextWithEntities::Simple(u"Outer"_q);
	parentItem.blocks = { childList };
	parentList.listItems = { parentItem };
	const auto nested = Unigram::MessageFormatting::Prepare({ parentList });
	Require(nested[0].text.text.text == u"• Outer\n  • Nested"_q,
		"list hierarchy was flattened or nested values were lost");

	auto report = Iv::RichPage();
	report.blocks = { heading, Unigram::MessageFormatting::Paragraph(TextWithEntities::Simple(u"Итоги месяца"_q)), parentList, quote };
	const auto spaced = Unigram::MessageFormatting::ToSimple(report);
	Require(spaced.text == u"😀 Heading\n\nИтоги месяца\n\n• Outer\n  • Nested\n\nA: 1\nB: 2"_q,
		"blank lines between report blocks disappeared");
	const auto ordinary = Unigram::MessageFormatting::ToOrdinary(report);
	Require(ordinary.has_value()
		&& Unigram::MessageFormatting::ToSimple(*ordinary).text == spaced.text,
		"blank lines disappeared after the ordinary editor round trip");
	Require(Unigram::MessageFormatting::ToSimple(report, spaced.text.size()).has_value()
		&& !Unigram::MessageFormatting::ToSimple(report, spaced.text.size() - 1).has_value(),
		"ordinary message limit ignored the restored blank lines or UTF-16 length");

	auto code = Block();
	code.kind = Kind::Code;
	code.language = u"bash"_q;
	code.text.text = TextWithEntities::Simple(u"npm run report\n\n# literal **stars**"_q);
	auto quotedParagraphs = Block();
	quotedParagraphs.kind = Kind::Quote;
	quotedParagraphs.blocks = { Unigram::MessageFormatting::Paragraph(TextWithEntities::Simple(u"First"_q)), code,
		Unigram::MessageFormatting::Paragraph(TextWithEntities::Simple(u"Second"_q)) };
	auto quotedPage = Iv::RichPage();
	quotedPage.blocks = { quotedParagraphs };
	const auto spacedQuote = Unigram::MessageFormatting::ToSimple(quotedPage);
	Require(spacedQuote.text == u"First\n\nnpm run report\n\n# literal **stars**\n\nSecond"_q
		&& ranges::none_of(spacedQuote.entities, [](const auto &entity) { return entity.type() == EntityType::Pre; }),
		"quoted paragraphs lost blank lines or gained an invalid nested pre entity");

	const auto imported = Iv::Editor::BlocksFromMarkdown(kReportMarkdown, Iv::RichMessageLimits(), 0);
	Require(imported.has_value() && !imported->truncated, "the sales report was not parsed completely");
	auto fullReport = Iv::RichPage();
	fullReport.blocks = imported->blocks;
	const auto fullText = Unigram::MessageFormatting::ToSimple(fullReport);
	Require(fullText.text == kReportPlain, "sales report paragraphs, table values, lists or code changed");
	const auto fullOrdinary = Unigram::MessageFormatting::ToOrdinary(fullReport);
	Require(fullOrdinary.has_value()
		&& Unigram::MessageFormatting::ToSimple(*fullOrdinary).text == kReportPlain,
		"sales report lost blank lines during the ordinary editor round trip");
	const auto reportLink = ranges::find(fullText.entities, EntityType::CustomUrl, &EntityInText::type);
	Require(reportLink != fullText.entities.end()
		&& reportLink->offset() == fullText.text.indexOf(u"аналитика продаж"_q)
		&& reportLink->length() == 16,
		"restored blank lines moved the sales report link to the wrong text");
	std::puts("PASS: real Qt formatter model preserves tables, headings, links, UTF-16 offsets and the source");
}
