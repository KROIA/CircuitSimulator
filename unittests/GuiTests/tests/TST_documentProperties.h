// @file TST_documentProperties.h
// @brief Properties of the sheet, labels and graphics, the project properties dialog and the project settings (T-114):
// a new project's sheet is A3 landscape (D-046); choosing A3 in Properties draws the frame, `none` removes it; a title
// typed in Properties shows in the title block; custom sheet fields; a label renamed and a text graphic changed, one
// undo step each; dialog.projectProperties sets the H2 fields in one step; an ERC code set to "off" on the ERC page
// hides its finding, and the page lists every ERC code; the title block layouts of T-218 (the project's layout, the
// sheet's override, the header strip, a project and a sheet field), one undo step each. Unthreaded; no sleeps.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>

namespace DocumentPropertiesTestHelpers
{
	using namespace CircuitSimulator;

	inline const Definition* currentBlock(MainWindow& window)
	{
		const CommandContext& context = window.session().context();
		return context.project.definition(context.block);
	}

	inline const Sheet* currentSheet(MainWindow& window)
	{
		const Definition* block = currentBlock(window);
		return block ? block->sheet(window.session().context().sheet) : nullptr;
	}

	// A new project, unthreaded, with the Properties panel shown.
	inline bool newProject(MainWindow& window)
	{
		window.session().setThreaded(false);
		return window.session().run(QStringLiteral("file.new")).ok && window.session().run(QStringLiteral("view.panel.properties"), { { "visible", true } }).ok;
	}

	// Waits for the field `field` of the rebuilt form.
	template<typename T>
	T* waitFind(const QString& field)
	{
		T* found = nullptr;
		UnitTest::Gui::waitFor([&]() {
			QApplication::processEvents();
			found = UnitTest::Gui::find<T>(field);
			return found != nullptr && found->isVisible();
		});
		return found;
	}

	// Types `text` into a line edit and presses Return.
	inline bool enter(QLineEdit* line, const QString& text)
	{
		return line && UnitTest::Gui::clearAndType(line, text) && UnitTest::Gui::keyClick(line, Qt::Key_Return);
	}

	// Selects the item of `combo` with `data`, waiting for the rebuilt form first.
	inline bool chooseData(const QString& field, const QString& data)
	{
		QComboBox* combo = waitFind<QComboBox>(field);
		return combo && UnitTest::Gui::selectComboIndex(combo, combo->findData(data));
	}

	// The view's pixel at grid point `p` (the view in the light theme).
	inline QColor pixelAt(SheetView& view, const QPointF& p)
	{
		const QImage image = view.grab().toImage();
		const QPointF at = view.toViewport(p) * image.devicePixelRatio();
		return image.pixelColor(int(at.x()), int(at.y()));
	}

	// The view's pixels inside the grid rectangle `rect`.
	inline QImage pixelsIn(SheetView& view, const QRectF& rect)
	{
		const QImage image = view.grab().toImage();
		const qreal ratio = image.devicePixelRatio();
		const QRectF pixels(view.toViewport(rect.topLeft()) * ratio, view.toViewport(rect.bottomRight()) * ratio);
		return image.copy(pixels.toRect());
	}
}

class TST_documentProperties : public UnitTest::Test
{
	TEST_CLASS(TST_documentProperties)
public:
	TST_documentProperties()
		: Test("TST_documentProperties")
	{
		ADD_TEST(TST_documentProperties::formatShowsFrame);
		ADD_TEST(TST_documentProperties::titleShowsInTitleBlock);
		ADD_TEST(TST_documentProperties::sheetFieldsAndAspects);
		ADD_TEST(TST_documentProperties::labelAndGraphic);
		ADD_TEST(TST_documentProperties::projectPropertiesDialog);
		ADD_TEST(TST_documentProperties::ercOffHidesFinding);
		ADD_TEST(TST_documentProperties::ercPageListsEveryCode);
		ADD_TEST(TST_documentProperties::defaultFormatOfNewSheets);
		ADD_TEST(TST_documentProperties::titleBlockLayouts);
	}

private:
	// D-046: file.new gives the default A3 landscape. Choosing `none` in Properties removes the frame, A3 landscape
	// draws it again (its left line at x = 4 in the theme's ink; x = 8 before T-218); each choice is one undo step.
	TEST_FUNCTION(formatShowsFrame)
	{
		TEST_START;
		using namespace DocumentPropertiesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));
		TEST_ASSERT(currentSheet(window) && currentSheet(window)->format == QStringLiteral("A3-landscape"));
		SheetView& view = window.sheetView();
		view.setTheme(Theme::Kind::Light);
		const Theme& theme = Theme::get(Theme::Kind::Light);
		view.fitRect(QRectF(0, 0, 20, 20));
		const QPointF onFrame(4, 12.3);
		TEST_ASSERT(pixelAt(view, onFrame) == theme.ink);
		QLabel* frame = waitFind<QLabel>(QStringLiteral("properties.sheet.frame"));
		const QString withFrame = frame ? frame->text() : QString();

		const int steps = window.session().undoStack().count();
		TEST_ASSERT(chooseData(QStringLiteral("properties.sheet.format"), QStringLiteral("none")));
		TEST_COMPARE(currentSheet(window)->format, QStringLiteral("none"));
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		TEST_ASSERT(pixelAt(view, onFrame) != theme.ink);
		frame = waitFind<QLabel>(QStringLiteral("properties.sheet.frame"));
		TEST_ASSERT(frame && frame->text() != withFrame);

		TEST_ASSERT(chooseData(QStringLiteral("properties.sheet.format"), QStringLiteral("A3-landscape")));
		TEST_COMPARE(currentSheet(window)->format, QStringLiteral("A3-landscape"));
		TEST_COMPARE(window.session().undoStack().count(), steps + 2);
		TEST_ASSERT(pixelAt(view, onFrame) == theme.ink);
		TEST_ASSERT(window.session().isEnabled(QStringLiteral("view.fitPage")));
	}

	// A title typed into Properties is one project.setProperties step and is drawn in the title cell of the title
	// block (the view's pixels there change; the page SVG has the text).
	TEST_FUNCTION(titleShowsInTitleBlock)
	{
		TEST_START;
		using namespace DocumentPropertiesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));
		const CommandContext& context = window.session().context();
		const SheetLayout layout = sheetLayout(context.project, context.block, context.sheet);
		TEST_ASSERT(layout.hasPaper());
		// T-218: a new project has the compact layout; its title cell is 70..175 mm from the strip's left, its top 12 mm
		// (the ISO cell 50..130 mm x 20 mm before).
		TEST_ASSERT(layout.style == TitleBlockStyle::Compact);
		const double mm = 1.0 / context.project.settings.gridMm;
		const QRectF titleCell(layout.titleBlock.left() + 70 * mm, layout.titleBlock.top(), 105 * mm, 12 * mm);
		SheetView& view = window.sheetView();
		view.setTheme(Theme::Kind::Light);
		view.fitRect(layout.titleBlock);
		const QImage before = pixelsIn(view, titleCell);

		QLineEdit* title = waitFind<QLineEdit>(QStringLiteral("properties.project.title"));
		const int steps = window.session().undoStack().count();
		TEST_ASSERT(enter(title, QStringLiteral("Pump station")));
		TEST_COMPARE(context.project.properties.title, QStringLiteral("Pump station"));
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		const QImage after = pixelsIn(view, titleCell);
		TEST_ASSERT(!before.isNull() && before.size() == after.size());
		TEST_ASSERT(before != after);
		const QString svg = QString::fromUtf8(renderSheetSvg(context.project, *currentBlock(window), context.sheet, layout.paper, 4, true));
		TEST_ASSERT(svg.contains(QStringLiteral("Pump station")));

		// The other H2 fields: one step each.
		QLineEdit* company = waitFind<QLineEdit>(QStringLiteral("properties.project.company"));
		TEST_ASSERT(enter(company, QStringLiteral("ACME")));
		TEST_COMPARE(context.project.properties.company, QStringLiteral("ACME"));
		TEST_COMPARE(window.session().undoStack().count(), steps + 2);
		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(context.project.properties.company.isEmpty());
	}

	// The sheet's name, aspects and custom fields: a new field by name, its text, Remove; one step each.
	TEST_FUNCTION(sheetFieldsAndAspects)
	{
		TEST_START;
		using namespace DocumentPropertiesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));
		const int steps = window.session().undoStack().count();
		TEST_ASSERT(enter(waitFind<QLineEdit>(QStringLiteral("properties.sheet.name")), QStringLiteral("Power")));
		TEST_COMPARE(currentSheet(window)->name, QStringLiteral("Power"));
		TEST_ASSERT(enter(waitFind<QLineEdit>(QStringLiteral("properties.sheet.function")), QStringLiteral("A1")));
		TEST_COMPARE(currentSheet(window)->function, QStringLiteral("A1"));
		TEST_ASSERT(enter(waitFind<QLineEdit>(QStringLiteral("properties.sheet.location")), QStringLiteral("S2")));
		TEST_COMPARE(currentSheet(window)->location, QStringLiteral("S2"));
		TEST_COMPARE(window.session().undoStack().count(), steps + 3);

		// A refused aspect shows why and keeps the model.
		TEST_ASSERT(enter(waitFind<QLineEdit>(QStringLiteral("properties.sheet.function")), QStringLiteral("=A1")));
		TEST_COMPARE(currentSheet(window)->function, QStringLiteral("A1"));
		QLabel* message = UnitTest::Gui::find<QLabel>("properties.message");
		TEST_ASSERT(message && !message->text().isEmpty());

		TEST_ASSERT(enter(waitFind<QLineEdit>(QStringLiteral("properties.sheet.field.new")), QStringLiteral("approval")));
		TEST_ASSERT(currentSheet(window)->fields.count(QStringLiteral("approval")) == 1);
		QLineEdit* approval = waitFind<QLineEdit>(QStringLiteral("properties.sheet.field.approval"));
		TEST_ASSERT(approval && ForeignInputGuardTestHelpers::waitForFocus(approval));
		TEST_ASSERT(enter(approval, QStringLiteral("2026-11-14 KR")));
		TEST_COMPARE(currentSheet(window)->fields.at(QStringLiteral("approval")), QStringLiteral("2026-11-14 KR"));
		TEST_COMPARE(window.session().undoStack().count(), steps + 5);
		QPushButton* remove = waitFind<QPushButton>(QStringLiteral("properties.sheet.field.approval.remove"));
		TEST_ASSERT(UnitTest::Gui::click(remove));
		TEST_ASSERT(currentSheet(window)->fields.empty());
		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(currentSheet(window)->fields.at(QStringLiteral("approval")), QStringLiteral("2026-11-14 KR"));

		// A project field the same way.
		TEST_ASSERT(enter(waitFind<QLineEdit>(QStringLiteral("properties.project.field.new")), QStringLiteral("order")));
		TEST_ASSERT(enter(waitFind<QLineEdit>(QStringLiteral("properties.project.field.order")), QStringLiteral("4711")));
		TEST_COMPARE(window.session().context().project.properties.fields.at(QStringLiteral("order")), QStringLiteral("4711"));
	}

	// A selected label: rename in one step; a selected text graphic: text and colour, one edit.setGraphic each.
	TEST_FUNCTION(labelAndGraphic)
	{
		TEST_START;
		using namespace DocumentPropertiesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));
		const CommandResult placed = window.session().run(QStringLiteral("edit.placeLabel"), { { "name", "L+" }, { "kind", "pageReference" }, { "x", 20 }, { "y", 20 } });
		TEST_ASSERT(placed.ok);
		const Id label = Id(placed.data.toULongLong());
		window.session().setSelection({ label });
		QLineEdit* name = waitFind<QLineEdit>(QStringLiteral("properties.label.name"));
		TEST_ASSERT(name && name->text() == QStringLiteral("L+"));
		QComboBox* kind = UnitTest::Gui::find<QComboBox>("properties.label.kind");
		TEST_ASSERT(kind && !kind->currentText().isEmpty());
		const int steps = window.session().undoStack().count();
		TEST_ASSERT(enter(name, QStringLiteral("M-")));
		TEST_COMPARE(currentBlock(window)->label(label)->name, QStringLiteral("M-"));
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);

		const QVariantMap text{ { "type", "text" }, { "at", "30,30" }, { "text", "Note" } };
		const CommandResult added = window.session().run(QStringLiteral("edit.addGraphic"), { { "shape", text } });
		TEST_ASSERT_M(added.ok, "edit.addGraphic of a text");
		const Id graphic = Id(added.data.toULongLong());
		window.session().setSelection({ graphic });
		QLineEdit* content = waitFind<QLineEdit>(QStringLiteral("properties.graphic.text"));
		TEST_ASSERT(content && content->text() == QStringLiteral("Note"));
		const int before = window.session().undoStack().count();
		TEST_ASSERT(enter(content, QStringLiteral("Main switch")));
		TEST_COMPARE(currentBlock(window)->graphic(graphic)->shape.text, QStringLiteral("Main switch"));
		TEST_ASSERT(chooseData(QStringLiteral("properties.graphic.stroke"), QStringLiteral("warn")));
		TEST_COMPARE(currentBlock(window)->graphic(graphic)->shape.stroke, QStringLiteral("warn"));
		TEST_COMPARE(currentBlock(window)->graphic(graphic)->shape.text, QStringLiteral("Main switch"));
		TEST_COMPARE(window.session().undoStack().count(), before + 2);
		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_COMPARE(currentBlock(window)->graphic(graphic)->shape.stroke, QStringLiteral("ink"));
	}

	// dialog.projectProperties: every H2 field; OK sets the changed ones in one step; a custom field without a name is
	// refused in the dialog.
	TEST_FUNCTION(projectPropertiesDialog)
	{
		TEST_START;
		using namespace DocumentPropertiesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		QAction* open = window.actionHub().action(QStringLiteral("dialog.projectProperties"));
		TEST_ASSERT(open && !open->isEnabled());	// no project
		TEST_ASSERT(newProject(window));
		TEST_ASSERT(open->isEnabled());
		const int steps = window.session().undoStack().count();

		TEST_ASSERT(UnitTest::Gui::triggerAction(open));
		ProjectPropertiesDialog* dialog = nullptr;
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() {
			dialog = UnitTest::Gui::find<ProjectPropertiesDialog>("dialog.projectProperties");
			return dialog && dialog->isVisible();
		}));
		if (!dialog)
			return;
		for (const char* key : { "title", "drawingNumber", "documentRevision", "company", "customer", "plant", "location", "author", "checkedBy" })
			TEST_ASSERT_M(dialog->findChild<QLineEdit*>(QStringLiteral("projectProperties.") + QLatin1String(key)) != nullptr, key);
		dialog->findChild<QLineEdit*>("projectProperties.drawingNumber")->setText(QStringLiteral("D-0815"));
		dialog->findChild<QLineEdit*>("projectProperties.checkedBy")->setText(QStringLiteral("AK"));
		TEST_ASSERT(UnitTest::Gui::click(dialog->findChild<QPushButton*>("projectProperties.fields.add")));
		QTableWidget& fields = dialog->fields();
		fields.setCurrentItem(nullptr);
		fields.item(fields.rowCount() - 1, 1)->setText(QStringLiteral("text without a name"));
		QDialogButtonBox* buttons = dialog->findChild<QDialogButtonBox*>("projectProperties.buttons");
		TEST_ASSERT(UnitTest::Gui::click(buttons->button(QDialogButtonBox::Ok)));
		TEST_ASSERT(dialog->isVisible());
		TEST_ASSERT(!dialog->findChild<QLabel*>("projectProperties.error")->text().isEmpty());
		TEST_COMPARE(window.session().undoStack().count(), steps);

		fields.item(fields.rowCount() - 1, 0)->setText(QStringLiteral("order"));
		TEST_ASSERT(UnitTest::Gui::click(buttons->button(QDialogButtonBox::Ok)));
		TEST_ASSERT(UnitTest::Gui::waitFor([&]() { return UnitTest::Gui::find<ProjectPropertiesDialog>("dialog.projectProperties") == nullptr || !dialog->isVisible(); }));
		const ProjectProperties& properties = window.session().context().project.properties;
		TEST_COMPARE(properties.drawingNumber, QStringLiteral("D-0815"));
		TEST_COMPARE(properties.checkedBy, QStringLiteral("AK"));
		TEST_COMPARE(properties.fields.at(QStringLiteral("order")), QStringLiteral("text without a name"));
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(window.session().context().project.properties.drawingNumber.isEmpty());
	}

	// The star-delta example's N rail gives erc.danglingWireEnd; "off" on the ERC page hides it, one undo step brings
	// it back.
	TEST_FUNCTION(ercOffHidesFinding)
	{
		TEST_START;
		using namespace CircuitSimulator;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		window.session().setThreaded(false);
		TEST_ASSERT(window.openProject(QStringLiteral(":/examples/stardelta.csim")));
		QAction* check = window.actionHub().action(QStringLiteral("erc.run"));
		const auto rows = [](const QString& code) {
			int count = 0;
			QTableWidget* table = UnitTest::Gui::find<QTableWidget>("messages.table");
			for (int row = 0; table && row < table->rowCount(); ++row)
				if (table->item(row, 0) && table->item(row, 0)->data(Qt::UserRole).toString() == code)
					++count;
			return count;
		};
		const QString code = QStringLiteral("erc.danglingWireEnd");
		TEST_ASSERT(UnitTest::Gui::triggerAction(check));
		TEST_COMPARE(rows(code), 1);

		bool accepted = false;
		UnitTest::Gui::onNextWindow("projectSettingsDialog", [&accepted, &code](QWidget* dialog) {
			QComboBox* severity = dialog->findChild<QComboBox*>(QStringLiteral("projectSettings.severity.") + code);
			QDialogButtonBox* buttons = dialog->findChild<QDialogButtonBox*>("projectSettings.buttons");
			if (severity && buttons && severity->currentIndex() == 0)
			{
				severity->setCurrentIndex(severity->findData(QStringLiteral("off")));
				accepted = UnitTest::Gui::click(buttons->button(QDialogButtonBox::Ok));
			}
			if (QDialog* modal = qobject_cast<QDialog*>(dialog); modal && modal->isVisible())
				modal->reject();
		});
		const int steps = window.session().undoStack().count();
		TEST_ASSERT(UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("dialog.projectSettings"))));
		TEST_ASSERT(accepted);
		const auto& erc = window.session().context().project.settings.erc;
		TEST_ASSERT(erc.size() == 1 && erc.count(code) && erc.at(code) == ErcSeverity::Off);
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);
		TEST_ASSERT(UnitTest::Gui::triggerAction(check));
		TEST_COMPARE(rows(code), 0);

		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(UnitTest::Gui::triggerAction(check));
		TEST_COMPARE(rows(code), 1);
	}

	// Every ERC code core/src emits has a row on the ERC page (with the code's own severity first); tag aspects and the
	// default sheet format are on the General page.
	TEST_FUNCTION(ercPageListsEveryCode)
	{
		TEST_START;
		using namespace CircuitSimulator;

		MainWindow window;
		std::set<std::string> listed;
		for (const ProjectSettingsDialog::ErcCheck& check : ProjectSettingsDialog::ercChecks())
			listed.insert(check.code);
		const std::filesystem::path src = std::filesystem::path(CS_CORE_DIR) / "src";
		const std::regex literal("\"(erc\\.[A-Za-z]+)\"");
		std::set<std::string> codes;
		std::error_code error;
		for (const auto& entry : std::filesystem::recursive_directory_iterator(src, error))
		{
			const std::string extension = entry.path().extension().string();
			if (!entry.is_regular_file() || (extension != ".cpp" && extension != ".h"))
				continue;
			std::ifstream in(entry.path(), std::ios::binary);
			std::stringstream content;
			content << in.rdbuf();
			const std::string text = content.str();
			for (std::sregex_iterator it(text.begin(), text.end(), literal), end; it != end; ++it)
				if (!window.session().registry().info(QString::fromStdString((*it)[1].str())))	// erc.run is a command
					codes.insert((*it)[1].str());
		}
		TEST_ASSERT(!error && codes.count("erc.unconnectedPin") && codes.count("erc.outsideFrame"));
		std::string missing;
		for (const std::string& code : codes)
			if (!listed.count(code))
				missing += "\n  " + code;
		TEST_ASSERT_M(missing.empty(), "ERC codes without a row on the ERC page:" + missing);

		Project project;
		project.settings.erc[QStringLiteral("erc.unusedDevice")] = ErcSeverity::Error;
		project.settings.erc[QStringLiteral("erc.someFutureCheck")] = ErcSeverity::Info;
		ProjectSettingsDialog dialog(project);
		QComboBox* unused = dialog.findChild<QComboBox*>("projectSettings.severity.erc.unusedDevice");
		TEST_ASSERT(unused && unused->currentData().toString() == QStringLiteral("error"));
		QComboBox* aspects = dialog.findChild<QComboBox*>("projectSettings.tagAspects");
		QComboBox* format = dialog.findChild<QComboBox*>("projectSettings.defaultSheetFormat");
		TEST_ASSERT(aspects && aspects->currentData().toString() == QStringLiteral("auto"));
		TEST_ASSERT(format && format->currentData().toString() == QStringLiteral("A3-landscape"));
		TEST_ASSERT(dialog.changes().isEmpty());
		unused->setCurrentIndex(0);	// back to its own severity
		aspects->setCurrentIndex(aspects->findData(QStringLiteral("always")));
		format->setCurrentIndex(format->findData(QStringLiteral("A4-portrait")));
		const QVariantMap changes = dialog.changes();
		TEST_COMPARE(changes.value("tagAspects").toString(), QStringLiteral("always"));
		TEST_COMPARE(changes.value("defaultSheetFormat").toString(), QStringLiteral("A4-portrait"));
		const QVariantList ercChanges = changes.value("erc").toList();
		TEST_ASSERT(ercChanges.size() == 1 && ercChanges.front().toMap().value("code") == QStringLiteral("erc.someFutureCheck"));
	}

	// D-046: block.fromSelection and sheet.add give the project's default format.
	TEST_FUNCTION(defaultFormatOfNewSheets)
	{
		TEST_START;
		using namespace DocumentPropertiesTestHelpers;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));
		ProjectSession& session = window.session();
		TEST_ASSERT(session.run(QStringLiteral("project.setSettings"), { { "defaultSheetFormat", "A4-portrait" } }).ok);
		const CommandResult added = session.run(QStringLiteral("sheet.add"));
		TEST_ASSERT(added.ok);
		TEST_COMPARE(currentBlock(window)->sheet(Id(added.data.toULongLong()))->format, QStringLiteral("A4-portrait"));

		const CommandResult placed = session.run(QStringLiteral("edit.place"), { { "definition", "Lamp" }, { "x", 20 }, { "y", 20 } });
		TEST_ASSERT(placed.ok);
		const CommandResult block = session.run(QStringLiteral("block.fromSelection"), { { "name", "Lamps" }, { "elements", QVariantList{ placed.data } } });
		TEST_ASSERT_M(block.ok, "block.fromSelection");
		const Definition* created = session.context().project.definition(QUuid(block.data.toMap().value("definition").toString()));
		TEST_ASSERT(created && !created->sheets().empty());
		if (created && !created->sheets().empty())
			TEST_COMPARE(created->sheets().front().format, QStringLiteral("A4-portrait"));
	}

	// T-218: a new project has the compact layout. In Properties: the circuit (a sheet field) and the address (a project
	// field) show in the strip; the header strip checkbox adds the top strip; the project's layout combo switches to
	// ISO; the sheet's combo overrides it with `none` (no title block, the frame stays) and back to the project's. One
	// undo step each; undo restores everything.
	TEST_FUNCTION(titleBlockLayouts)
	{
		TEST_START;
		using namespace DocumentPropertiesTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));
		const CommandContext& context = window.session().context();
		const auto layout = [&]() { return sheetLayout(context.project, context.block, context.sheet); };
		const auto svg = [&]() {
			return QString::fromUtf8(renderSheetSvg(context.project, *currentBlock(window), context.sheet, layout().paper, 4, true));
		};
		TEST_ASSERT(context.project.properties.titleBlock == TitleBlockStyle::Compact);
		TEST_ASSERT(layout().style == TitleBlockStyle::Compact && layout().drawing.bottom() < layout().frame.bottom());
		const int steps = window.session().undoStack().count();

		TEST_ASSERT(enter(waitFind<QLineEdit>(QStringLiteral("properties.sheet.circuit")), QStringLiteral("0 - 9")));
		TEST_COMPARE(currentSheet(window)->circuit, QStringLiteral("0 - 9"));
		TEST_ASSERT(enter(waitFind<QLineEdit>(QStringLiteral("properties.project.address")), QStringLiteral("Main street 1")));
		TEST_COMPARE(context.project.properties.address, QStringLiteral("Main street 1"));
		TEST_COMPARE(window.session().undoStack().count(), steps + 2);
		TEST_ASSERT(svg().contains(QStringLiteral("0 - 9")) && svg().contains(QStringLiteral("Main street 1")));

		QCheckBox* header = waitFind<QCheckBox>(QStringLiteral("properties.project.headerStrip"));
		TEST_ASSERT(header && header->isEnabled() && !header->isChecked());
		TEST_ASSERT(UnitTest::Gui::click(header));
		TEST_ASSERT(context.project.properties.headerStrip);
		TEST_ASSERT(!layout().headerStrip.isEmpty() && layout().drawing.top() > layout().frame.top());
		TEST_COMPARE(window.session().undoStack().count(), steps + 3);

		TEST_ASSERT(chooseData(QStringLiteral("properties.project.titleBlock"), QStringLiteral("iso")));
		TEST_ASSERT(context.project.properties.titleBlock == TitleBlockStyle::Iso);
		TEST_ASSERT(layout().style == TitleBlockStyle::Iso && layout().drawing == layout().frame);
		TEST_COMPARE(window.session().undoStack().count(), steps + 4);
		header = waitFind<QCheckBox>(QStringLiteral("properties.project.headerStrip"));
		TEST_ASSERT(header && !header->isEnabled());	// the header strip belongs to the compact layout

		TEST_ASSERT(chooseData(QStringLiteral("properties.sheet.titleBlock"), QStringLiteral("none")));
		TEST_ASSERT(currentSheet(window)->titleBlock == TitleBlockStyle::None);
		TEST_ASSERT(layout().titleBlock.isEmpty() && !layout().frame.isEmpty());
		TEST_COMPARE(window.session().undoStack().count(), steps + 5);
		TEST_ASSERT(chooseData(QStringLiteral("properties.sheet.titleBlock"), QStringLiteral("project")));
		TEST_ASSERT(!currentSheet(window)->titleBlock.has_value());
		TEST_ASSERT(layout().style == TitleBlockStyle::Iso);
		TEST_COMPARE(window.session().undoStack().count(), steps + 6);

		for (int k = 0; k < 6; ++k)
			TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		TEST_ASSERT(context.project.properties.titleBlock == TitleBlockStyle::Compact && !context.project.properties.headerStrip);
		TEST_ASSERT(context.project.properties.address.isEmpty() && currentSheet(window)->circuit.isEmpty());
		TEST_ASSERT(!currentSheet(window)->titleBlock.has_value());
	}
};

TEST_INSTANTIATE(TST_documentProperties);
