// @file CrossReferenceLayout.cpp
// @brief crossReferenceLayout(): contact mirrors under drivers, "/sheet.column" next to followers and page references,
// designations; cached per sheet.
#include "CrossReferenceLayout.h"
#include "model/Designation.h"
#include "render/HitTest.h"
#include "Geometry.h"
#include "SymbolPainter.h"
#include <algorithm>
#include <mutex>
#include <optional>
#include <set>

namespace CircuitSimulator
{
	namespace Painting
	{
		namespace
		{
			constexpr double kDrawingGap = 0.4;			// from a part's drawing to its mirror or "/1.3" (T-134)
			constexpr double kHeadHeight = 0.9;			// the glyph row
			constexpr double kGlyphWidth = 0.6;
			constexpr double kGlyphHeight = 0.7;
			constexpr double kRowHeight = 0.55;
			constexpr double kColumnPad = 0.2;			// inside a column, left and right
			constexpr double kTextGap = 6 * kPixel;		// a follower's or page reference's text from its box
			constexpr double kPartnerGap = 0.3;			// between the partners of a page reference
			constexpr double kStackGap = kPixel;		// a follower's text under its tag (T-216)
			constexpr std::size_t kCacheSize = 8;		// as the cross-reference engine: a few open sheets

			double textWidth(const QString& text)
			{
				return uprightTextBox(QPointF(), text, TextAnchor::Left, kCrossReferenceTextSize, QFont::Normal).width();
			}

			double textHeight(const QString& text)
			{
				return uprightTextBox(QPointF(), text, TextAnchor::Left, kCrossReferenceTextSize, QFont::Normal).height();
			}

			CrossReferenceText makeText(CrossReferenceText::Kind kind, Id source, const QPointF& at, TextAnchor anchor, const QString& text,
										Id target, const CrossReferencePlace& place)
			{
				CrossReferenceText item;
				item.kind = kind;
				item.source = source;
				item.at = at;
				item.anchor = anchor;
				item.text = text;
				item.box = uprightTextBox(at, text, anchor, kCrossReferenceTextSize, QFont::Normal);
				item.target = target;
				item.place = place;
				return item;
			}

			// The mirror of `driver` (top centre at `top`): columns main, NO, NC as present, rows in mirror order.
			void layMirror(const DeviceCrossReference& device, Id driver, const QPointF& top, CrossReferenceLayout& layout)
			{
				static const CrossReferenceContact::Kind kKinds[] = { CrossReferenceContact::Kind::Main, CrossReferenceContact::Kind::NormallyOpen,
																	   CrossReferenceContact::Kind::NormallyClosed };
				struct Column
				{
					CrossReferenceContact::Kind kind;
					std::vector<const CrossReferenceContact*> rows;
					double width = 0;
				};
				std::vector<Column> columns;
				for (const CrossReferenceContact::Kind kind : kKinds)
				{
					Column column{ kind, {}, kGlyphWidth };
					for (const CrossReferenceContact& contact : device.contacts)
						if (contact.kind == kind)
						{
							column.rows.push_back(&contact);
							column.width = std::max(column.width, textWidth(contact.mirrorText()));
						}
					if (!column.rows.empty())
					{
						column.width += 2 * kColumnPad;
						columns.push_back(std::move(column));
					}
				}
				if (columns.empty())
					return;

				double width = 0;
				std::size_t rows = 0;
				for (const Column& column : columns)
				{
					width += column.width;
					rows = std::max(rows, column.rows.size());
				}
				const double height = kHeadHeight + double(rows) * kRowHeight;
				ContactMirrorLook look;
				look.driver = driver;
				look.bounds = QRectF(top.x() - width / 2, top.y(), width, height);
				const double headLine = look.bounds.top() + kHeadHeight;
				look.lines.emplace_back(look.bounds.left(), headLine, look.bounds.right(), headLine);
				double left = look.bounds.left();
				for (std::size_t c = 0; c < columns.size(); ++c)
				{
					const Column& column = columns[c];
					if (c > 0)
						look.lines.emplace_back(left, look.bounds.top(), left, look.bounds.bottom());
					const double centre = left + column.width / 2;
					look.glyphs.emplace_back(QRectF(centre - kGlyphWidth / 2, look.bounds.top() + (kHeadHeight - kGlyphHeight) / 2, kGlyphWidth, kGlyphHeight),
											 column.kind);
					for (std::size_t r = 0; r < column.rows.size(); ++r)
					{
						const CrossReferenceContact& contact = *column.rows[r];
						const QPointF at(left + kColumnPad, headLine + (double(r) + 0.5) * kRowHeight);
						layout.texts.push_back(makeText(CrossReferenceText::Kind::MirrorRow, driver, at, TextAnchor::Left, contact.mirrorText(),
														contact.instance, contact.place));
					}
					left += column.width;
				}
				layout.mirrors.push_back(std::move(look));
			}

			// The partners of a page reference beyond its flag: in the label's direction, side by side when level,
			// stacked when vertical; in partner order, read left to right or top to bottom.
			void layPartners(const PageReferenceCrossReference& reference, const Label& label, const CrossReferences& references,
							 CrossReferenceLayout& layout)
			{
				std::vector<const PageReferenceCrossReference*> partners;
				for (const Id partner : reference.partners)
					if (const PageReferenceCrossReference* found = references.pageReference(partner))
						partners.push_back(found);
				if (partners.empty())
					return;
				const QRectF bounds = labelLook(label).bounds;
				const QPointF p(label.position);
				const int turns = ((label.rotation / 90) % 4 + 4) % 4;
				const auto text = [](const PageReferenceCrossReference* partner) { return QLatin1Char('/') + partner->place.location; };
				if (turns % 2 == 0)
				{
					double total = 0;
					for (const PageReferenceCrossReference* partner : partners)
						total += textWidth(text(partner)) + kPartnerGap;
					total -= kPartnerGap;
					double x = turns == 0 ? bounds.right() + kTextGap : bounds.left() - kTextGap - total;
					for (const PageReferenceCrossReference* partner : partners)
					{
						layout.texts.push_back(makeText(CrossReferenceText::Kind::Partner, label.id(), QPointF(x, p.y()), TextAnchor::Left, text(partner),
														partner->label, partner->place));
						x += textWidth(text(partner)) + kPartnerGap;
					}
					return;
				}
				const bool down = turns == 1;
				const std::size_t count = partners.size();
				for (std::size_t k = 0; k < count; ++k)
				{
					const double y = down ? bounds.bottom() + kTextGap + (double(k) + 0.5) * kRowHeight
										  : bounds.top() - kTextGap - (double(count - k) - 0.5) * kRowHeight;
					layout.texts.push_back(makeText(CrossReferenceText::Kind::Partner, label.id(), QPointF(p.x(), y), TextAnchor::Center,
													text(partners[k]), partners[k]->label, partners[k]->place));
				}
			}

			// Moves the mirror laid last and its texts from `firstText` on by `by`.
			void shiftLastMirror(CrossReferenceLayout& layout, std::size_t firstText, const QPointF& by)
			{
				ContactMirrorLook& look = layout.mirrors.back();
				look.bounds.translate(by);
				for (QLineF& line : look.lines)
					line.translate(by);
				for (auto& glyph : look.glyphs)
					glyph.first.translate(by);
				for (std::size_t k = firstText; k < layout.texts.size(); ++k)
				{
					layout.texts[k].at += by;
					layout.texts[k].box.translate(by);
				}
			}

			// The box of a driver's tag ("{tag}" field) where its symbol puts it, when it is shown there (not hidden, not
			// moved); null otherwise.
			QRectF defaultTagBox(const Project& project, const Instance& instance, const QString& designation, const QString& standard)
			{
				const Definition* definition = project.definition(instance.definition);
				const Symbol* symbol = definition ? symbolOf(*definition, standard) : nullptr;
				if (!symbol || designation.isEmpty())
					return QRectF();
				const int turns = ((instance.rotation / 90) % 4 + 4) % 4;
				for (const SymbolText& field : symbol->texts)
					if (field.text.contains(QLatin1String("{tag}")))
					{
						if (labelHidden(instance, field.key) || !labelOffset(instance, field.key).isNull())
							return QRectF();
						return uprightTextBox(Geometry::toSheet(instance, field.position), designation, orientAnchor(field.anchor, turns, instance.mirrored),
											  fieldTextSize(field), QFont::DemiBold);
					}
				return QRectF();
			}

			// Where a follower's `text` ("/1.3") goes when its symbol has the tag on the left (tagLeftOfContact(), T-216):
			// under the tag where its symbol puts it and aligned with it, or over it when the tag sits above the part (a
			// turned contact). Nullopt for any other symbol and while the tag is hidden or moved: the text then keeps its
			// place left of the drawing.
			std::optional<std::pair<QPointF, TextAnchor>> underTag(const Project& project, const Instance& instance, const QString& designation,
																	const QString& standard, const QString& text)
			{
				const Definition* definition = project.definition(instance.definition);
				const Symbol* symbol = definition ? symbolOf(*definition, standard) : nullptr;
				if (!symbol || !tagLeftOfContact(*definition, *symbol))
					return std::nullopt;
				const QRectF tag = defaultTagBox(project, instance, designation, standard);
				if (tag.isNull())
					return std::nullopt;
				const int turns = ((instance.rotation / 90) % 4 + 4) % 4;
				TextAnchor anchor = TextAnchor::Center;
				for (const SymbolText& field : symbol->texts)
					if (field.text.contains(QLatin1String("{tag}")))
					{
						anchor = orientAnchor(field.anchor, turns, instance.mirrored);
						break;
					}
				const double below = tag.bottom() + kStackGap + textHeight(text) / 2;
				switch (anchor)
				{
				case TextAnchor::Bottom:
					return std::make_pair(QPointF(tag.center().x(), tag.top() - kStackGap - textHeight(text) / 2), TextAnchor::Center);
				case TextAnchor::Left:
					return std::make_pair(QPointF(tag.left(), below), TextAnchor::Left);
				case TextAnchor::Right:
					return std::make_pair(QPointF(tag.right(), below), TextAnchor::Right);
				default:
					return std::make_pair(QPointF(tag.center().x(), below), TextAnchor::Center);
				}
			}

			std::shared_ptr<const CrossReferenceLayout> compute(const Project& project, const Definition& block, const Sheet& sheet,
																const CrossReferences& references, const QString& standard)
			{
				auto layout = std::make_shared<CrossReferenceLayout>();
				const bool inProject = project.definition(block.id()) != nullptr;
				std::set<Id> followers;
				for (const Instance& instance : sheet.instances())
				{
					QString designation;
					if (const Device* device = instance.device() != 0 ? block.device(instance.device()) : nullptr)
					{
						// deviceDesignation() reads the block from the project; a block outside it (a preview) shows its tag.
						designation = inProject ? deviceDesignation(project, block.id(), sheet.id(), device->id()) : device->tag;
						if (!designation.isEmpty())
							layout->designations.emplace(instance.id(), designation);
					}
					const DeviceCrossReference* device = references.deviceOfInstance(instance.id());
					if (!device)
						continue;
					const bool drives = std::any_of(device->drivers.begin(), device->drivers.end(),
													[&instance](const CrossReferenceDriver& driver) { return driver.instance == instance.id(); });
					// A driver's mirror: its symbol's default and the instance's override (T-220); a follower's text: hidden.
					if (drives ? !contactMirrorShown(project, instance, standard) : labelHidden(instance, crossReferenceTextKey()))
						continue;
					// The offset is in the part's frame (D-055): it turns and mirrors with the part. The default place keeps
					// its gap to what the symbol draws, not to its (larger) bounds (T-134).
					const QPointF offset = Geometry::toSheetVector(instance, labelOffset(instance, crossReferenceTextKey()));
					QRectF box = drawingBounds(project, instance, standard);
					if (drives)
					{
						// The symbol's placeholder (T-220): its anchor turns and mirrors with the part; else centred below.
						const Definition* definition = project.definition(instance.definition);
						const Symbol* symbol = definition ? symbolOf(*definition, standard) : nullptr;
						const bool placed = symbol && symbol->mirror && symbol->mirror->at;
						const std::size_t mirrors = layout->mirrors.size();
						const std::size_t firstText = layout->texts.size();
						layMirror(*device, instance.id(), placed ? Geometry::toSheet(instance, *symbol->mirror->at) : QPointF(box.center().x(), box.bottom() + kDrawingGap),
								  *layout);
						if (layout->mirrors.size() == mirrors)
							continue;
						// A tag below the drawing (a coil turned by 90 degrees) keeps the mirror under it; a placed mirror stays
						// where its symbol puts it.
						QPointF by = offset;
						if (const QRectF tag = placed ? QRectF() : defaultTagBox(project, instance, designation, standard); !tag.isNull() && tag.intersects(layout->mirrors.back().bounds))
							by.ry() += tag.bottom() + kDrawingGap / 2 - layout->mirrors.back().bounds.top();
						if (!by.isNull())
							shiftLastMirror(*layout, firstText, by);
					}
					else if (!device->drivers.empty() && followers.insert(instance.id()).second)
					{
						const CrossReferenceDriver& driver = device->drivers.front();
						const QString text = QLatin1Char('/') + driver.place.location;
						// A contact with its tag on the left (T-216): "/1.3" under the tag.
						if (const auto at = underTag(project, instance, designation, standard, text))
						{
							layout->texts.push_back(makeText(CrossReferenceText::Kind::Driver, instance.id(), at->first + offset, at->second, text,
															 driver.instance, driver.place));
							continue;
						}
						// A timer's contact draws the delay mark left of its blade (T-190): "/1.3" keeps its gap to it.
						if (const ContactDelay delay = contactDelay(project, block, instance); delay != ContactDelay::None)
						{
							const Definition* definition = project.definition(instance.definition);
							const Symbol* symbol = definition ? symbolOf(*definition, standard) : nullptr;
							const QRectF local = symbol ? symbolDrawingBounds(delayedContactSymbol(*symbol, delay)) : QRectF();
							if (!local.isNull())
								box = QRectF(Geometry::toSheet(instance, local.topLeft()), Geometry::toSheet(instance, local.bottomRight())).normalized();
						}
						layout->texts.push_back(makeText(CrossReferenceText::Kind::Driver, instance.id(),
														 QPointF(box.left() - kDrawingGap, box.center().y()) + offset, TextAnchor::Right, text,
														 driver.instance, driver.place));
					}
				}
				for (const Label& label : sheet.labels())
					if (label.kind == Label::Kind::PageReference)
						if (const PageReferenceCrossReference* reference = references.pageReference(label.id()))
							layPartners(*reference, label, references, *layout);
				return layout;
			}

			struct CacheEntry
			{
				QUuid block;
				Id sheet = 0;
				std::shared_ptr<const CrossReferences> references;	// held: its identity tells an unchanged project
				QString standard;
				TagScheme tags;
				bool inProject = false;
				std::shared_ptr<const CrossReferenceLayout> layout;
			};
		}

		std::shared_ptr<const CrossReferenceLayout> crossReferenceLayout(const Project& project, const Definition& block, Id sheet,
																		 const QString& standard)
		{
			CS_RENDER_PROFILING_FUNCTION(CS_COLOR_STAGE_3);
			const Sheet* shown = block.sheet(sheet);
			if (!shown)
				return std::make_shared<const CrossReferenceLayout>();
			// The engine's result is the same object while the block, every definition and the grid pitch are unchanged;
			// designations also depend on the tag scheme, which renews no stamp.
			std::shared_ptr<const CrossReferences> references = crossReferences(project, block);
			const bool inProject = project.definition(block.id()) != nullptr;

			static std::mutex mutex;
			static std::vector<CacheEntry> cache;	// most recently used first
			const std::lock_guard<std::mutex> lock(mutex);
			const auto hit = std::find_if(cache.begin(), cache.end(), [&](const CacheEntry& entry) {
				return entry.block == block.id() && entry.sheet == sheet && entry.references == references && entry.standard == standard
					&& entry.tags == project.settings.tags && entry.inProject == inProject;
			});
			if (hit != cache.end())
			{
				std::rotate(cache.begin(), hit, hit + 1);
				return cache.front().layout;
			}

			CS_RENDER_PROFILING_BLOCK("lay out cross-references", CS_COLOR_STAGE_4);
			std::shared_ptr<const CrossReferenceLayout> layout = compute(project, block, *shown, *references, standard);
			cache.erase(std::remove_if(cache.begin(), cache.end(), [&](const CacheEntry& entry) { return entry.block == block.id() && entry.sheet == sheet; }),
						cache.end());
			cache.insert(cache.begin(), CacheEntry{ block.id(), sheet, std::move(references), standard, project.settings.tags, inProject, layout });
			if (cache.size() > kCacheSize)
				cache.pop_back();
			return layout;
		}
	}

	QPointF contactMirrorAnchor(const Symbol& symbol)
	{
		if (symbol.mirror && symbol.mirror->at)
			return *symbol.mirror->at;
		QRectF box = symbolDrawingBounds(symbol);
		if (box.isNull())
			box = symbol.bounds.normalized();
		return QPointF(box.center().x(), box.bottom() + Painting::kDrawingGap);
	}

	bool contactMirrorShown(const Project& project, const Instance& instance, const QString& standard)
	{
		const auto found = instance.texts.find(Painting::crossReferenceTextKey());
		if (found != instance.texts.end() && found->second.hidden)
			return false;
		if (found != instance.texts.end() && found->second.shown)
			return true;
		const Definition* definition = project.definition(instance.definition);
		const Symbol* symbol = definition ? symbolOf(*definition, standard) : nullptr;
		return !symbol || !symbol->mirror || symbol->mirror->shown;
	}
}
