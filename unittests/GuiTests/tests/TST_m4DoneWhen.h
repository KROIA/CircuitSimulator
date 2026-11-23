// @file TST_m4DoneWhen.h
// @brief The M4 done-when through the GUI (T-124; M4 plan: "a multi-sheet star-delta project prints to PDF with
// cross-references and a BOM, and a new part drawn in the symbol editor is placed and simulated").
// (a) File > Open Example opens the star-delta documentation example; File > Print (test hook: a PDF-format QPrinter, no
// print dialog, no printer) and the Export dialog write a 6-page PDF (Power, Control, Lamps, BOM, wire list); the same
// pages exported as SVG through the Export dialog carry every contact mirror row, every "/sheet.column" beside a
// contact and a page reference, the BOM's order numbers and the wire list's connections.
// (b) The component browser's New Part button makes "Buzzer" from Load; in its symbol editor a circle with the fill
// rule "on -> lamp" is drawn and both pins are dragged to new places; the part, a supply and a pushbutton are placed
// from the component browser and wired with the wire tool; in the running simulation pressing the pushbutton fills
// the circle with the lamp colour. Unthreaded; synthetic input in a ForeignInputGuard; condition-based waits only.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_m4Helpers.h"
#include "tests/TST_componentBrowser.h"
#include "tests/TST_latchSlice.h"
#include "tests/TST_symbolEditor.h"
#include "tests/TST_symbolEditorPages.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPointer>
#include <QPrinter>
#include <QPushButton>
#include <QTemporaryDir>
#include <QToolButton>
#include <algorithm>
#include <map>

class TST_m4DoneWhen : public UnitTest::Test
{
	TEST_CLASS(TST_m4DoneWhen)
public:
	TST_m4DoneWhen()
		: Test("TST_m4DoneWhen")
	{
		ADD_TEST(TST_m4DoneWhen::starDeltaDocPrintsWithCrossReferencesAndBom);
		ADD_TEST(TST_m4DoneWhen::newPartDrawnPlacedAndSimulated);
	}

private:
	TEST_FUNCTION(starDeltaDocPrintsWithCrossReferencesAndBom)
	{
		TEST_START;
		using namespace M4TestHelpers;
		using OutputUiTestHelpers::pdfPageCount;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		MainWindow window;
		TEST_ASSERT(openStarDeltaDoc(window));
		const Project& project = window.session().context().project;
		const Definition* root = rootBlock(window);
		TEST_ASSERT(root != nullptr);
		if (!root)
			return;

		// The document: the three sheets, then the BOM and the wire list.
		const std::vector<DocumentPage> pages = documentPages(project, uiLanguage(), true);
		TEST_COMPARE(pages.size(), std::size_t(6));
		if (pages.size() != 6)
			return;
		std::map<Id, std::size_t> pageOfSheet;
		for (std::size_t k = 0; k < 3; ++k)
		{
			TEST_ASSERT(pages[k].report == nullptr && pages[k].block == project.root);
			pageOfSheet[pages[k].sheet] = k;
		}
		TEST_COMPARE(pages[0].sheet, sheetNamed(*root, QStringLiteral("Power")));
		TEST_COMPARE(pages[1].sheet, sheetNamed(*root, QStringLiteral("Control")));
		TEST_COMPARE(pages[2].sheet, sheetNamed(*root, QStringLiteral("Lamps")));
		for (std::size_t k = 3; k < 6; ++k)
			TEST_ASSERT_M(pages[k].report != nullptr, "page " + std::to_string(k + 1) + " is a report page");

		// File > Print: the test hook stands in for the print dialog and sends all pages to a PDF file.
		PrintTools* print = window.findChild<PrintTools*>(QStringLiteral("printTools"));
		TEST_ASSERT(print != nullptr);
		if (!print)
			return;
		const QString printed = dir.filePath(QStringLiteral("printed.pdf"));
		int offered = 0;
		print->setPrintPrompt([&](QPrinter& printer, int pageCount, int) {
			offered = pageCount;
			printer.setOutputFormat(QPrinter::PdfFormat);
			printer.setOutputFileName(printed);
			printer.setPrintRange(QPrinter::AllPages);
			return true;
		});
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.print")));
		TEST_ASSERT(waitUntil([&]() { return pdfPageCount(printed) == 6; }));
		TEST_COMPARE(offered, 6);
		TEST_COMPARE(pdfPageCount(printed), 6);

		// File > Export...: PDF of the whole document with the reports (the defaults).
		ExportDialog* dialog = OutputUiTestHelpers::openDialog<ExportDialog>(window, QStringLiteral("dialog.export"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		const QString exported = dir.filePath(QStringLiteral("stardelta-doc.pdf"));
		dialog->findChild<QLineEdit*>(QStringLiteral("dialog.export.file"))->setText(exported);
		QPointer<ExportDialog> shown(dialog);
		TEST_ASSERT(UnitTest::Gui::click(dialog->findChild<QPushButton*>(QStringLiteral("dialog.export.ok"))));
		TEST_ASSERT(waitUntil([&]() { return !shown || !shown->isVisible(); }));
		TEST_COMPARE(pdfPageCount(exported), 6);

		// The same pages as SVG (one file per page) to read their texts.
		dialog = OutputUiTestHelpers::openDialog<ExportDialog>(window, QStringLiteral("dialog.export"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		TEST_ASSERT(OutputUiTestHelpers::choose(*dialog, QStringLiteral("dialog.export.format"), QStringLiteral("svg")));
		TEST_ASSERT(OutputUiTestHelpers::choose(*dialog, QStringLiteral("dialog.export.scope"), QStringLiteral("all")));
		QCheckBox* reports = dialog->findChild<QCheckBox*>(QStringLiteral("dialog.export.reports"));
		TEST_ASSERT(reports && reports->isChecked());
		dialog->findChild<QLineEdit*>(QStringLiteral("dialog.export.file"))->setText(dir.filePath(QStringLiteral("doc.svg")));
		shown = dialog;
		TEST_ASSERT(UnitTest::Gui::click(dialog->findChild<QPushButton*>(QStringLiteral("dialog.export.ok"))));
		TEST_ASSERT(waitUntil([&]() { return !shown || !shown->isVisible(); }));
		std::vector<QString> svg;
		for (int k = 1; k <= 6; ++k)
		{
			svg.push_back(textOf(dir.filePath(QStringLiteral("doc-%1.svg").arg(k))));
			TEST_ASSERT_M(!svg.back().isEmpty(), "SVG page " + std::to_string(k));
		}
		TEST_ASSERT(!QFile::exists(dir.filePath(QStringLiteral("doc-7.svg"))));
		const QString reportText = svg[3] + svg[4] + svg[5];

		// Cross-references: every mirror row on its driver's page, "/sheet.column" beside every contact and every page
		// reference with a partner.
		const std::shared_ptr<const CrossReferences> references = crossReferences(project, *root);
		TEST_ASSERT(references != nullptr);
		if (!references)
			return;
		int mirrorRows = 0;
		int contactTexts = 0;
		for (const DeviceCrossReference& device : references->devices)
		{
			if (device.drivers.empty())
				continue;
			const auto driverPage = pageOfSheet.find(device.drivers.front().place.sheet);
			TEST_ASSERT(driverPage != pageOfSheet.end());
			if (driverPage == pageOfSheet.end())
				continue;
			for (const QString& row : device.mirror())
			{
				TEST_ASSERT_M(svg[driverPage->second].contains(row), "mirror row \"" + row.toStdString() + "\" on page " + std::to_string(driverPage->second + 1));
				++mirrorRows;
			}
			for (const CrossReferenceContact& contact : device.contacts)
			{
				const auto contactPage = pageOfSheet.find(contact.place.sheet);
				TEST_ASSERT(contactPage != pageOfSheet.end());
				if (contactPage == pageOfSheet.end())
					continue;
				const QString text = QLatin1Char('/') + device.driverLocation();
				TEST_ASSERT_M(svg[contactPage->second].contains(text), "\"" + text.toStdString() + "\" beside a contact on page " + std::to_string(contactPage->second + 1));
				++contactTexts;
			}
		}
		TEST_ASSERT_M(mirrorRows >= 10 && contactTexts >= 10, QStringLiteral("mirror rows %1, contact texts %2").arg(mirrorRows).arg(contactTexts).toStdString());
		int partnerTexts = 0;
		for (const PageReferenceCrossReference& reference : references->pageReferences)
		{
			const auto page = pageOfSheet.find(reference.place.sheet);
			if (page == pageOfSheet.end() || reference.partners.empty())
				continue;
			const PageReferenceCrossReference* partner = references->pageReference(reference.partners.front());
			TEST_ASSERT(partner != nullptr);
			if (!partner)
				continue;
			const QString text = QLatin1Char('/') + partner->place.location;
			TEST_ASSERT_M(svg[page->second].contains(text), "page reference partner \"" + text.toStdString() + "\" on page " + std::to_string(page->second + 1));
			++partnerTexts;
		}
		TEST_ASSERT(partnerTexts >= 4);

		// The BOM: every order number on the report pages; the wire list: its connections.
		const CommandResult bom = window.session().run(QStringLiteral("query.bom"));
		TEST_ASSERT(bom.ok && !bom.data.toList().isEmpty());
		int orderNumbers = 0;
		for (const QVariant& row : bom.data.toList())
		{
			const QString number = row.toMap().value(QStringLiteral("orderNumber")).toString();
			if (number.isEmpty())
				continue;
			TEST_ASSERT_M(reportText.contains(number), "BOM order number " + number.toStdString());
			++orderNumbers;
		}
		TEST_ASSERT(orderNumbers >= 8);
		const CommandResult wires = window.session().run(QStringLiteral("query.wireList"));
		TEST_ASSERT(wires.ok && !wires.data.toList().isEmpty());
		if (wires.ok && !wires.data.toList().isEmpty())
		{
			const QVariantMap first = wires.data.toList().front().toMap();
			const QVariantMap last = wires.data.toList().back().toMap();
			for (const QVariantMap& row : { first, last })
				for (const char* key : { "from", "to" })
					TEST_ASSERT_M(reportText.contains(row.value(QLatin1String(key)).toString().toHtmlEscaped()),
								  "wire list " + std::string(key) + " " + row.value(QLatin1String(key)).toString().toStdString());
		}
		for (std::size_t k = 3; k < 6; ++k)
			TEST_ASSERT_M(svg[k].contains(pages[k].report->name.toHtmlEscaped()), "report name on page " + std::to_string(k + 1));
	}

	TEST_FUNCTION(newPartDrawnPlacedAndSimulated)
	{
		TEST_START;
		using namespace M4TestHelpers;
		using SymbolEditorPagesTestHelpers::showEditorPage;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(newProject(window));
		ProjectSession& session = window.session();
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.library"), { { "visible", true } }).ok);
		SheetView* rootView = &window.sheetView();

		// 1. New Part in the component browser: Load, named Buzzer.
		QToolButton* newPart = waitFind<QToolButton>(QStringLiteral("componentBrowser.newPart"));
		TEST_ASSERT(newPart && newPart->isEnabled());
		if (!newPart)
			return;
		TEST_ASSERT(UnitTest::Gui::click(newPart));
		NewPartDialog* dialog = waitFind<NewPartDialog>(QStringLiteral("dialog.newPart"));
		TEST_ASSERT(dialog != nullptr);
		if (!dialog)
			return;
		TEST_ASSERT(dialog->setBehaviour(QStringLiteral("Load")));
		TEST_ASSERT(UnitTest::Gui::clearAndType(&dialog->nameField(), QStringLiteral("Buzzer")));
		QDialogButtonBox* buttons = UnitTest::Gui::find<QDialogButtonBox>(QStringLiteral("newPart.buttons"));
		TEST_ASSERT(buttons && UnitTest::Gui::click(buttons->button(QDialogButtonBox::Ok)));
		QUuid part;
		TEST_ASSERT(waitUntil([&]() {
			for (const auto& [id, definition] : session.context().project.definitions())
				if (definition.kind() == Definition::Kind::Part && localized(definition.name, "en") == QStringLiteral("Buzzer"))
					part = id;
			return !part.isNull() && window.symbolEditors().editor(part) != nullptr;
		}));
		SymbolEditor* editor = window.symbolEditors().editor(part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;

		// 2. Draw: a circle with the fill rule "on -> lamp".
		const int circle = SymbolEditorPagesTestHelpers::drawCircle(window, *editor, QPointF(0, 0));
		TEST_ASSERT(circle >= 0);
		if (circle < 0)
			return;
		SymbolRulesPage* rules = editor->panel()->findChild<SymbolRulesPage*>();
		TEST_ASSERT(rules != nullptr && showEditorPage(*editor, QStringLiteral(".page.rules")));
		if (!rules)
			return;
		SymbolEditorPagesTestHelpers::selectShape(*editor, std::size_t(circle));
		TEST_ASSERT(UnitTest::Gui::click(UnitTest::Gui::find<QPushButton>(editor->objectName() + QStringLiteral(".rules.add"))));
		QComboBox* signal = waitFind<QComboBox>(editor->objectName() + QStringLiteral(".rules.state.0.signal"));
		TEST_ASSERT(signal != nullptr);
		if (signal && signal->currentText() != QStringLiteral("on"))
			TEST_ASSERT(SymbolEditorPagesTestHelpers::pick(signal, signal->findText(QStringLiteral("on"))));
		const Symbol* symbol = SymbolEditorPagesTestHelpers::storedSymbol(window, part);
		TEST_ASSERT(symbol && symbol->shapes.size() > std::size_t(circle) && symbol->shapes[std::size_t(circle)].rules.size() == 1);
		if (!symbol || symbol->shapes.size() <= std::size_t(circle) || symbol->shapes[std::size_t(circle)].rules.size() != 1)
			return;
		const std::size_t number = SymbolRulesPage::ruleNumber(*symbol, std::size_t(circle), 0);

		// 3. Pins: both of Load's pins dragged one grid step outwards with the select tool (one step each).
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("symbol.select"))));
		SheetView& canvas = editor->canvas();
		showPoint(canvas, QPointF(0, 0));	// 100 %: one grid step is more than the select tool's drag threshold
		TEST_COMPARE(editor->draft().pins.size(), std::size_t(2));
		if (editor->draft().pins.size() != 2)
			return;
		for (std::size_t k = 0; k < 2; ++k)
		{
			const QPoint from = editor->draft().pins[k].position;
			const QPoint out = std::abs(from.y()) >= std::abs(from.x()) ? QPoint(0, from.y() < 0 ? -1 : 1) : QPoint(from.x() < 0 ? -1 : 1, 0);
			const int before = steps(window);
			SymbolEditorTestHelpers::dragGrid(canvas, QPointF(from), QPointF(from + out));
			TEST_ASSERT(waitUntil([&]() { return editor->draft().pins.size() == 2 && editor->draft().pins[k].position == from + out; }));
			TEST_COMPARE(steps(window), before + 1);
		}
		const Definition* buzzer = session.context().project.definition(part);
		TEST_ASSERT(buzzer && buzzer->pins().size() == 2);

		// 4. Back to the sheet; place supply, pushbutton and the buzzer from the component browser.
		QWidget* rootPage = SymbolEditorPagesTestHelpers::pageOf(window, rootView);
		TEST_ASSERT(rootPage != nullptr);
		if (!rootPage)
			return;
		window.centreArea().showPage(rootPage);
		// The editor showed the Properties dock for its pages (T-143); hidden again, the sheet has room for the three parts.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.panel.properties"), { { "visible", false } }).ok);
		TEST_ASSERT(waitUntil([&]() { return &window.sheetView() == rootView && rootView->isVisible(); }));
		rootView->setZoom(1, QPointF());
		rootView->setOrigin(QPointF(-2, -2));
		QApplication::processEvents();
		QLineEdit* filter = waitFind<QLineEdit>(QStringLiteral("componentBrowser.filter"));
		TEST_ASSERT(filter != nullptr);
		if (!filter)
			return;
		QString why;
		const auto placeFromBrowser = [&](const QString& definition, int source, const QPoint& at) -> Id {
			ComponentBrowserTestHelpers::setSearch(*filter, QString());	// a filtered-out part has no tile
			QToolButton* tile = window.componentBrowser().tile(definition, source);
			if (!tile)
				return why = QStringLiteral("no tile ") + definition, 0;
			ComponentBrowserTestHelpers::setSearch(*filter, tile->property("name").toString());
			tile = window.componentBrowser().tile(definition, source);
			if (!tile || !waitUntil([tile]() { return tile->isVisible(); }) || !UnitTest::Gui::click(tile))
				return why = QStringLiteral("tile not shown ") + definition, 0;
			PlaceTool* tool = dynamic_cast<PlaceTool*>(&rootView->tool());
			if (!tool || tool->definition() != QUuid::fromString(definition))
				return why = QStringLiteral("not armed ") + definition, 0;
			ComponentBrowserTestHelpers::clickGrid(*rootView, QPointF(at));
			UnitTest::Gui::keyClick(rootView, Qt::Key_Escape);
			const Id placed = ComponentBrowserTestHelpers::instanceAt(window, at);
			if (!placed)
				why = QStringLiteral("nothing at the click ") + definition;
			return placed;
		};
		const Id supply = placeFromBrowser(kSupply, ComponentBrowser::kAnySource, QPoint(10, 10));
		const Id button = placeFromBrowser(kPushbuttonNo, ComponentBrowser::kAnySource, QPoint(20, 10));
		const Id instance = placeFromBrowser(idText(part), ComponentBrowser::kProjectSource, QPoint(30, 10));
		TEST_ASSERT_M(supply && button && instance, QStringLiteral("placed %1 %2 %3: %4").arg(supply).arg(button).arg(instance).arg(why).toStdString());
		if (!supply || !button || !instance)
			return;
		ComponentBrowserTestHelpers::setSearch(*filter, QString());

		// The pins of each part, top first.
		const Project& project = session.context().project;
		const auto pinsTopFirst = [&](Id id) {
			std::vector<QPoint> points;
			const Instance* placed = rootBlock(window)->instance(id);
			const Definition* definition = placed ? project.definition(placed->definition) : nullptr;
			if (definition)
				for (const PinDecl& pin : pinsOf(project, *definition))
					points.push_back(placed->pinPosition(pin));
			std::sort(points.begin(), points.end(), [](const QPoint& a, const QPoint& b) { return a.y() != b.y() ? a.y() < b.y() : a.x() < b.x(); });
			return points;
		};
		const std::vector<QPoint> s = pinsTopFirst(supply);
		const std::vector<QPoint> b = pinsTopFirst(button);
		const std::vector<QPoint> z = pinsTopFirst(instance);
		TEST_ASSERT(s.size() == 2 && b.size() == 2 && z.size() == 2);
		if (s.size() != 2 || b.size() != 2 || z.size() != 2)
			return;
		TEST_ASSERT_M(z[0].y() < b[0].y() && z[1].y() > b[1].y(), "the moved pins reach beyond the pushbutton's");

		// 5. Wire with the wire tool: supply + to the pushbutton, the pushbutton to the buzzer, the buzzer back to
		// supply -. Every corner is clicked on a straight line from the last, and each chain ends on a pin.
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("tool.wire"))));
		const int right = z[0].x() - 5;
		const int below = std::max(s[1].y(), z[1].y()) + 4;
		const std::vector<QPoint> first = s[0].y() == b[0].y() ? std::vector<QPoint>{ s[0], b[0] } : std::vector<QPoint>{ s[0], QPoint(s[0].x(), b[0].y()), b[0] };
		TEST_ASSERT(drawWire(window, first));
		TEST_ASSERT(drawWire(window, { b[1], QPoint(right, b[1].y()), QPoint(right, z[0].y()), z[0] }));
		TEST_ASSERT(drawWire(window, { z[1], QPoint(z[1].x(), below), QPoint(s[1].x(), below), s[1] }));
		UnitTest::Gui::keyClick(rootView, Qt::Key_Escape);
		TEST_ASSERT(rootBlock(window)->sheets().front().wires().size() >= 5);

		// 6. Run: pressing the pushbutton fills the circle with the lamp colour; releasing clears it.
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.start")));
		TEST_ASSERT(waitUntil([&]() { return session.context().simulating(); }));
		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.05));
		const QString tag = tagOf(*rootBlock(window), instance);
		TEST_ASSERT(!tag.isEmpty());
		TEST_ASSERT(!LatchSliceTestHelpers::flag(session, tag + QStringLiteral(".on")));
		const QRectF box = instanceBounds(project, *rootBlock(window)->instance(instance));
		const QColor lamp = ParityTestHelpers::themeOf(*rootView).lamp;
		const int darkPixels = M3TestHelpers::colourInBox(*rootView, box, lamp);
		const std::optional<QPointF> at = rootView->viewportPosition(button);
		TEST_ASSERT(at.has_value());
		if (!at)
			return;
		LatchSliceTestHelpers::press(*rootView, *at);
		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.1));
		TEST_ASSERT_M(LatchSliceTestHelpers::flag(session, tag + QStringLiteral(".on")), tag.toStdString() + ".on while pressed");
		const AnimatedValue* pressed = rootView->animation().value({}, instance, number);
		TEST_ASSERT(pressed && pressed->value == SymbolValue(QStringLiteral("lamp")));
		TEST_ASSERT(waitUntil([&]() { return M3TestHelpers::colourInBox(*rootView, box, lamp) > darkPixels + 20; }));
		LatchSliceTestHelpers::release(*rootView, *at);
		TEST_ASSERT(LatchSliceTestHelpers::advance(session, 0.1));
		TEST_ASSERT(!LatchSliceTestHelpers::flag(session, tag + QStringLiteral(".on")));
		const AnimatedValue* released = rootView->animation().value({}, instance, number);
		TEST_ASSERT(!released || !(released->value == SymbolValue(QStringLiteral("lamp"))));
		TEST_ASSERT(M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.simulation"), QStringLiteral("sim.stop")));
		TEST_ASSERT(waitUntil([&]() { return !session.context().simulating(); }));
	}
};

TEST_INSTANTIATE(TST_m4DoneWhen);
