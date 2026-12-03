// @file SymbolEditors.cpp
// @brief The symbol editor tabs of the window, their commands and the Symbol ribbon tab.
#include "ui/SymbolEditors.h"
#include "edit/PartOperations.h"
#include "edit/Transaction.h"
#include "ui/ActionHub.h"
#include "ui/CentreArea.h"
#include "ui/MainWindow.h"
#include "ui/NewPartDialog.h"
#include "ui/SheetView.h"
#include "ui/SymbolDefinitionPages.h"
#include "ui/Translations.h"
#include "RibbonWidget.h"
#include <QAction>
#include <QComboBox>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <algorithm>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;

		struct ToolCommand
		{
			const char* id;
			SymbolEditor::Tool tool;
			const char* icon;
			const char* description;
			const char* title;
		};
		const ToolCommand kTools[] = {
			{ "symbol.select", SymbolEditor::Tool::Select, "tool.select",
			  QT_TRANSLATE_NOOP("Commands", "Selects, moves and resizes the shapes, text fields and pins of the symbol."), QT_TRANSLATE_NOOP("Commands", "Select") },
			{ "symbol.line", SymbolEditor::Tool::Line, "tool.line", QT_TRANSLATE_NOOP("Commands", "Draws lines in the symbol: drag, or click the start and the end."),
			  QT_TRANSLATE_NOOP("Commands", "Line") },
			{ "symbol.polyline", SymbolEditor::Tool::Polyline, "tool.polyline",
			  QT_TRANSLATE_NOOP("Commands", "Draws polylines in the symbol: click the corners, double-click to finish, click the first corner to close."),
			  QT_TRANSLATE_NOOP("Commands", "Polyline") },
			{ "symbol.rect", SymbolEditor::Tool::Rect, "tool.rect", QT_TRANSLATE_NOOP("Commands", "Draws rectangles in the symbol: drag, or click two opposite corners."),
			  QT_TRANSLATE_NOOP("Commands", "Rectangle") },
			{ "symbol.circle", SymbolEditor::Tool::Circle, "tool.circle",
			  QT_TRANSLATE_NOOP("Commands", "Draws circles in the symbol: drag from the centre, or click the centre and a point on the circle."),
			  QT_TRANSLATE_NOOP("Commands", "Circle") },
			{ "symbol.arc", SymbolEditor::Tool::Arc, "tool.arc", QT_TRANSLATE_NOOP("Commands", "Draws arcs in the symbol: click the centre, the start and the end (clockwise)."),
			  QT_TRANSLATE_NOOP("Commands", "Arc") },
			{ "symbol.text", SymbolEditor::Tool::Text, "tool.text", QT_TRANSLATE_NOOP("Commands", "Writes fixed texts in the symbol: click and type, Enter adds the text."),
			  QT_TRANSLATE_NOOP("Commands", "Text") },
			{ "symbol.textField", SymbolEditor::Tool::TextField, "tool.text",
			  QT_TRANSLATE_NOOP("Commands", "Adds text fields to the symbol: click and type a template such as {tag}; each placed part fills it in."),
			  QT_TRANSLATE_NOOP("Commands", "Text Field") },
			{ "symbol.pin", SymbolEditor::Tool::Pin, "generic",
			  QT_TRANSLATE_NOOP("Commands", "Adds pins to the symbol: click grid points; where the behaviour needs pins in pairs, two clicks add a pair."),
			  QT_TRANSLATE_NOOP("Commands", "Pin") },
		};

		enum class Arrange
		{
			ToFront,
			ToBack,
			Forward,
			Backward,
			Group,
			Ungroup,
			FitBounds
		};
		struct ArrangeCommand
		{
			const char* id;
			Arrange arrange;
			const char* description;
			const char* title;
		};
		const ArrangeCommand kArranges[] = {
			{ "symbol.toFront", Arrange::ToFront, QT_TRANSLATE_NOOP("Commands", "Draws the selected shapes of the symbol on top of the others."),
			  QT_TRANSLATE_NOOP("Commands", "Bring to Front") },
			{ "symbol.toBack", Arrange::ToBack, QT_TRANSLATE_NOOP("Commands", "Draws the selected shapes of the symbol below the others."), QT_TRANSLATE_NOOP("Commands", "Send to Back") },
			{ "symbol.forward", Arrange::Forward, QT_TRANSLATE_NOOP("Commands", "Moves the selected shapes of the symbol one step up in the drawing order."),
			  QT_TRANSLATE_NOOP("Commands", "Bring Forward") },
			{ "symbol.backward", Arrange::Backward, QT_TRANSLATE_NOOP("Commands", "Moves the selected shapes of the symbol one step down in the drawing order."),
			  QT_TRANSLATE_NOOP("Commands", "Send Backward") },
			{ "symbol.group", Arrange::Group, QT_TRANSLATE_NOOP("Commands", "Groups the selected shapes of the symbol; a group moves, scales and animates as one."),
			  QT_TRANSLATE_NOOP("Commands", "Group") },
			{ "symbol.ungroup", Arrange::Ungroup, QT_TRANSLATE_NOOP("Commands", "Splits the selected group of the symbol into its shapes (not a group with animation rules)."),
			  QT_TRANSLATE_NOOP("Commands", "Ungroup") },
			{ "symbol.fitBounds", Arrange::FitBounds, QT_TRANSLATE_NOOP("Commands", "Sets the bounds of the symbol to the box of its shapes and pins."),
			  QT_TRANSLATE_NOOP("Commands", "Fit Bounds") },
		};

		QString iconPath(const char* id)
		{
			return QStringLiteral(":/icons/commands/") + QString::fromLatin1(id) + QStringLiteral(".svg");
		}

		CommandResult refused(const QString& code, const QStringList& arguments, Diagnostic::Source source)
		{
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back({ Diagnostic::Severity::Error, code, arguments, {}, source });
			return result;
		}

		bool projectOpen(const CommandContext& context)
		{
			return !context.project.root.isNull();
		}

		// How often `definition` is placed on a sheet of the project.
		int placementsOf(const Project& project, const QUuid& definition)
		{
			int count = 0;
			for (const auto& [id, block] : project.definitions())
				for (const Sheet& sheet : block.sheets())
					count += int(std::count_if(sheet.instances().begin(), sheet.instances().end(),
											   [&definition](const Instance& instance) { return instance.definition == definition; }));
			return count;
		}

		// A part of the project by id (with or without braces) or English name.
		const Definition* findPart(const Project& project, const QString& text)
		{
			if (const Definition* byId = project.definition(QUuid::fromString(text)))
				return byId;
			for (const auto& [id, definition] : project.definitions())
				if (localized(definition.name, QStringLiteral("en")) == text)
					return &definition;
			return nullptr;
		}

		std::size_t shapeCount(const SymbolEditor& editor)
		{
			std::size_t count = 0;
			for (const SymbolItem& item : editor.selection())
				count += item.kind == SymbolItem::Kind::Shape ? 1 : 0;
			return count;
		}

		bool arrangeEnabled(const SymbolEditor& editor, Arrange arrange)
		{
			switch (arrange)
			{
			case Arrange::ToFront:
			case Arrange::ToBack:
			case Arrange::Forward:
			case Arrange::Backward:
				return shapeCount(editor) > 0;
			case Arrange::Group:
				return shapeCount(editor) >= 2;
			case Arrange::Ungroup:
			{
				const std::vector<SymbolItem>& selection = editor.selection();
				if (selection.size() != 1 || selection.front().kind != SymbolItem::Kind::Shape || selection.front().index >= editor.draft().symbol.shapes.size())
					return false;
				const SymbolShape& shape = editor.draft().symbol.shapes[selection.front().index];
				return shape.type == SymbolShape::Type::Group && shape.rules.empty();
			}
			case Arrange::FitBounds:
				break;
			}
			return !editor.draft().symbol.shapes.empty() || !editor.draft().pins.empty();
		}

		bool runArrange(SymbolEditor& editor, Arrange arrange)
		{
			switch (arrange)
			{
			case Arrange::ToFront:
				return editor.reorderSelection(ShapeOrder::ToFront);
			case Arrange::ToBack:
				return editor.reorderSelection(ShapeOrder::ToBack);
			case Arrange::Forward:
				return editor.reorderSelection(ShapeOrder::Forward);
			case Arrange::Backward:
				return editor.reorderSelection(ShapeOrder::Backward);
			case Arrange::Group:
				return editor.groupSelection();
			case Arrange::Ungroup:
				return editor.ungroupSelection();
			case Arrange::FitBounds:
				break;
			}
			return editor.fitBounds();
		}
	}

	const QStringList SymbolEditors::kToolCommands = { QStringLiteral("symbol.select"), QStringLiteral("symbol.line"),		QStringLiteral("symbol.polyline"),
													   QStringLiteral("symbol.rect"),	QStringLiteral("symbol.circle"),	QStringLiteral("symbol.arc"),
													   QStringLiteral("symbol.text"),	QStringLiteral("symbol.textField"), QStringLiteral("symbol.pin") };
	const QStringList SymbolEditors::kArrangeCommands = { QStringLiteral("symbol.toFront"), QStringLiteral("symbol.toBack"), QStringLiteral("symbol.forward"),
														  QStringLiteral("symbol.backward"), QStringLiteral("symbol.group"), QStringLiteral("symbol.ungroup"),
														  QStringLiteral("symbol.fitBounds") };

	SymbolEditors::SymbolEditors(MainWindow& window, ActionHub& hub)
		: QObject(&window)
		, m_window(window)
		, m_hub(hub)
	{
		for (const ToolCommand& command : kTools)
		{
			const SymbolEditor::Tool tool = command.tool;
			hub.setCheckedState(QString::fromLatin1(command.id), [this, tool]() { return m_active && m_active->tool() == tool; });
		}
		ProjectSession& session = hub.session();
		connect(&session, &ProjectSession::modeChanged, this, [this]() { updateTab(); });
		connect(&session, &ProjectSession::documentChanged, this, [this]() { updateTitles(); });
		connect(&session, &ProjectSession::cleanChanged, this, [this](bool clean) {	// T-144: saved, so the new baseline
			if (!clean)
				return;
			for (SymbolEditor* editor : editors())
				editor->markSaved();
			updateTitles();
		});
	}

	SymbolEditors::~SymbolEditors() = default;

	void SymbolEditors::addCommands(CommandRegistry& registry, std::function<SymbolEditors*()> editors)
	{
		registry.add({ QStringLiteral("view.symbolEditor"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Opens the symbol editor of a part or block of the project as a tab: shapes, text fields, pins, rules and metadata.")),
					   { { QStringLiteral("definition"), Type::Text, true,
						   QStringLiteral("part or block id or English name, in the project (copy a library part with part.new {from}); not the root") },
						 { QStringLiteral("standard"), Type::Text, false, QStringLiteral("IEC (default) or ANSI") },
						 { QStringLiteral("created"), Type::Bool, false,
						   QStringLiteral("the part was just made for this editor (New Part, Edit Copy): Discard on closing removes it") } },
					   CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Edit Symbol")), {}, iconPath("generic") },
					 projectOpen, [editors](CommandContext& context, const QVariantMap& args) {
						 const QString id = QStringLiteral("view.symbolEditor");
						 const QString text = args.value(QStringLiteral("definition")).toString();
						 const Definition* part = findPart(context.project, text);
						 if (!part)
							 return refused(QStringLiteral("edit.unknownDefinition"), { text }, Diagnostic::Source::Edit);
						 const QString shown = part->id().toString(QUuid::WithoutBraces);
						 if (part->id() == context.project.root)
							 return refused(QStringLiteral("edit.rootDefinition"), { shown }, Diagnostic::Source::Edit);
						 if (part->kind() != Definition::Kind::Part && part->kind() != Definition::Kind::Block)
							 return refused(QStringLiteral("edit.notPart"), { shown }, Diagnostic::Source::Edit);
						 const QString standard = args.value(QStringLiteral("standard"), QStringLiteral("IEC")).toString();
						 if (standard != QLatin1String("IEC") && standard != QLatin1String("ANSI"))
							 return refused(QStringLiteral("command.badArgument"), { id, QStringLiteral("standard") }, Diagnostic::Source::Command);
						 SymbolEditor* editor = editors()->open(part->id(), args.value(QStringLiteral("created")).toBool());
						 if (!editor)
							 return refused(QStringLiteral("edit.notPart"), { shown }, Diagnostic::Source::Edit);
						 editor->setStandard(standard);
						 CommandResult result;
						 result.data = shown;
						 return result;
					 });

		const auto activeEditable = [editors]() -> SymbolEditor* {
			SymbolEditors* all = editors();
			SymbolEditor* active = all ? all->active() : nullptr;
			return active && active->editable() ? active : nullptr;
		};
		for (const ToolCommand& command : kTools)
		{
			const SymbolEditor::Tool tool = command.tool;
			const QString id = QString::fromLatin1(command.id);
			registry.add({ id, QString::fromLatin1(command.description), {}, CommandFlag::EditMode, QString::fromLatin1(command.title), {}, iconPath(command.icon) },
						 [activeEditable, tool](const CommandContext&) {
							 const SymbolEditor* editor = activeEditable();
							 return editor && !(tool == SymbolEditor::Tool::Pin && editor->isBlock());	// a block's pins are its ports
						 },
						 [activeEditable, tool, id](CommandContext&, const QVariantMap&) {
							 SymbolEditor* editor = activeEditable();
							 if (!editor)
								 return refused(QStringLiteral("command.disabled"), { id }, Diagnostic::Source::Command);
							 editor->setTool(tool);
							 editor->canvas().setFocus(Qt::OtherFocusReason);
							 return CommandResult();
						 });
		}
		for (const ArrangeCommand& command : kArranges)
		{
			const Arrange arrange = command.arrange;
			const QString id = QString::fromLatin1(command.id);
			registry.add({ id, QString::fromLatin1(command.description), {}, CommandFlag::EditMode, QString::fromLatin1(command.title), {}, iconPath("generic") },
						 [activeEditable, arrange](const CommandContext&) {
							 const SymbolEditor* editor = activeEditable();
							 return editor && arrangeEnabled(*editor, arrange);
						 },
						 [activeEditable, arrange, id](CommandContext&, const QVariantMap&) {
							 SymbolEditor* editor = activeEditable();
							 if (!editor)
								 return refused(QStringLiteral("command.disabled"), { id }, Diagnostic::Source::Command);
							 runArrange(*editor, arrange);	// a refusal of its command is reported by the hub
							 return CommandResult();
						 });
		}

		// T-144: drop the unsaved changes of an open editor.
		registry.add({ QStringLiteral("symbol.discard"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands",
														"Drops the unsaved changes of an open symbol editor: puts the part or block back as it was when the editor opened or the project was last saved; a new part placed nowhere is removed.")),
					   { { QStringLiteral("definition"), Type::Text, true, QStringLiteral("part or block id with an open symbol editor") } },
					   CommandFlag::EditMode | CommandFlag::ChangesDocument, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Discard Symbol Changes")), {},
					   iconPath("generic") },
					 projectOpen, [editors](CommandContext& context, const QVariantMap& args) {
						 const QString id = QStringLiteral("symbol.discard");
						 SymbolEditors* all = editors();
						 const QUuid definition = QUuid::fromString(args.value(QStringLiteral("definition")).toString());
						 SymbolEditor* editor = all ? all->editor(definition) : nullptr;
						 if (!editor || !context.project.definition(definition))
							 return refused(QStringLiteral("command.badArgument"), { id, QStringLiteral("definition") }, Diagnostic::Source::Command);
						 Transaction transaction(context.project, id);
						 if (editor->isCreated() && placementsOf(context.project, definition) == 0)
							 transaction.removeDefinition(definition);
						 else if (editor->baseline())
							 SymbolEditor::restoreEditedContent(*transaction.edit(definition), *editor->baseline());
						 CommitResult commit = transaction.commit();
						 CommandResult result;
						 if (!commit.errors.empty())
						 {
							 result.ok = false;
							 result.diagnostics = std::move(commit.errors);
							 return result;
						 }
						 result.changes = std::move(commit.changes);
						 result.project = std::move(commit.project);
						 return result;
					 });

		// T-119: the New Part dialog.
		registry.add({ QStringLiteral("dialog.newPart"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Asks for the name, behaviour, category and standard of a new part; OK creates it and opens it in the symbol editor.")),
					   { { QStringLiteral("name"), Type::Text, false, QStringLiteral("English name filled in") },
						 { QStringLiteral("behaviour"), Type::Text, false, QStringLiteral("behaviour key selected (query.behaviours)") },
						 { QStringLiteral("category"), Type::Text, false, QStringLiteral("category key filled in; default custom") },
						 { QStringLiteral("standard"), Type::Text, false, QStringLiteral("IEC (default) or ANSI") } },
					   CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "New Part...")), {}, iconPath("dialog.newPart") },
					 projectOpen, [editors](CommandContext&, const QVariantMap& args) {
						 const QString id = QStringLiteral("dialog.newPart");
						 SymbolEditors* all = editors();
						 if (!all)
							 return refused(QStringLiteral("command.disabled"), { id }, Diagnostic::Source::Command);
						 const QString behaviour = args.value(QStringLiteral("behaviour")).toString();
						 const BehaviourInfo* info = behaviour.isEmpty() ? nullptr : behaviourInfo(behaviour);
						 if (!behaviour.isEmpty() && (!info || !info->authorable))
							 return refused(QStringLiteral("edit.unknownBehaviour"), { behaviour }, Diagnostic::Source::Edit);
						 const QString standard = args.value(QStringLiteral("standard"), QStringLiteral("IEC")).toString();
						 if (standard != QLatin1String("IEC") && standard != QLatin1String("ANSI"))
							 return refused(QStringLiteral("command.badArgument"), { id, QStringLiteral("standard") }, Diagnostic::Source::Command);
						 all->showNewPart(args);
						 return CommandResult();
					 });
	}

	void SymbolEditors::addMenuEntry(QMenu& menu, ActionHub& hub, const Definition* definition)
	{
		QAction* action = menu.addAction(tr("Edit Symbol"));
		action->setObjectName(QStringLiteral("project.menu.editSymbol"));
		// A part, or a block below the root (its own static symbol, T-119).
		const QUuid root = hub.session().context().project.root;
		const bool editable = definition && !definition->readOnly()
			&& (definition->kind() == Definition::Kind::Part || (definition->kind() == Definition::Kind::Block && definition->id() != root));
		action->setEnabled(editable && hub.isEnabled(QStringLiteral("view.symbolEditor")));
		const QString id = definition ? definition->id().toString(QUuid::WithoutBraces) : QString();
		connect(action, &QAction::triggered, &hub, [&hub, id]() { hub.run(QStringLiteral("view.symbolEditor"), { { QStringLiteral("definition"), id } }); });

		QAction* newPart = menu.addAction(tr("New Part..."));
		newPart->setObjectName(QStringLiteral("project.menu.newPart"));
		newPart->setEnabled(hub.isEnabled(QStringLiteral("dialog.newPart")));
		connect(newPart, &QAction::triggered, &hub, [&hub]() { hub.run(QStringLiteral("dialog.newPart")); });
	}

	NewPartDialog* SymbolEditors::showNewPart(const QVariantMap& arguments)
	{
		if (NewPartDialog* open = m_window.findChild<NewPartDialog*>(QStringLiteral("dialog.newPart"), Qt::FindDirectChildrenOnly))
		{
			open->setObjectName(QString());	// until it is deleted, nothing finds it by name
			open->close();
		}
		const CommandContext& context = m_hub.session().context();
		std::set<QString> categories;
		for (const auto& [id, definition] : context.project.definitions())
			if (definition.kind() == Definition::Kind::Part)
				categories.insert(definition.category);
		for (const Project& library : context.libraries)
			for (const auto& [id, definition] : library.definitions())
				if (definition.kind() == Definition::Kind::Part)
					categories.insert(definition.category);
		QStringList list;
		for (const QString& category : categories)
			list.append(category);
		ActionHub* hub = &m_hub;
		NewPartDialog* dialog = new NewPartDialog(list, [hub](const QString& name, const QString& behaviour, const QString& category, const QString& standard) {
			const CommandResult made = hub->run(QStringLiteral("part.new"), { { QStringLiteral("name"), name },
																			   { QStringLiteral("behaviour"), behaviour },
																			   { QStringLiteral("category"), category } });
			if (made.ok)
				hub->run(QStringLiteral("view.symbolEditor"),
						 { { QStringLiteral("definition"), made.data.toString() }, { QStringLiteral("standard"), standard }, { QStringLiteral("created"), true } });
			return made;
		}, &m_window);
		if (arguments.contains(QStringLiteral("name")))
			dialog->nameField().setText(arguments.value(QStringLiteral("name")).toString());
		if (arguments.contains(QStringLiteral("behaviour")))
			dialog->setBehaviour(arguments.value(QStringLiteral("behaviour")).toString());
		if (arguments.contains(QStringLiteral("category")))
			dialog->categoryBox().setCurrentText(arguments.value(QStringLiteral("category")).toString());
		if (arguments.contains(QStringLiteral("standard")))
			dialog->setStandard(arguments.value(QStringLiteral("standard")).toString());
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->open();
		return dialog;
	}

	void SymbolEditors::setRibbonTab(RibbonWidget::Ribbon* ribbon, RibbonWidget::RibbonTab* tab, QWidget* ribbonArea)
	{
		m_ribbon = ribbon;
		m_tab = tab;
		m_ribbonArea = ribbonArea;
		if (m_ribbon && m_tab)
			m_ribbon->setTabVisible(m_tab, false);
		updateTab();
	}

	SymbolEditor* SymbolEditors::editor(const QUuid& definition) const
	{
		const auto found = m_editors.find(definition);
		return found != m_editors.end() ? found->second.data() : nullptr;
	}

	SymbolEditor* SymbolEditors::open(const QUuid& definition, bool created)
	{
		const Project& project = m_hub.session().context().project;
		const Definition* part = project.definition(definition);
		if (!part || !(part->kind() == Definition::Kind::Part || (part->kind() == Definition::Kind::Block && definition != project.root)))
			return nullptr;
		SymbolEditor* opened = editor(definition);
		if (!opened)
		{
			opened = new SymbolEditor(m_hub, definition, &m_window.centreArea());
			opened->setCreated(created);
			opened->setTheme(m_theme);
			addSymbolPages(*opened);	// T-119: rules, parameters, actions, info
			m_editors[definition] = opened;
			connect(opened, &SymbolEditor::definitionGone, this, [this, opened]() { close(opened); });
			connect(opened, &SymbolEditor::stateChanged, this, [this, opened]() {
				if (opened == m_active)
					m_hub.refresh();
			});
			m_window.addCentreTab(opened, QString());
			updateTitles();
		}
		m_window.centreArea().showPage(opened);
		m_window.setActivePage(opened);	// its pages in the Properties dock (T-143)
		opened->canvas().setFocus(Qt::OtherFocusReason);
		focusChanged(&opened->canvas());	// active at once, also while the window is not the active one
		return opened;
	}

	std::vector<SymbolEditor*> SymbolEditors::editors() const
	{
		std::vector<SymbolEditor*> open;
		for (const auto& [definition, editor] : m_editors)
			if (editor)
				open.push_back(editor);
		return open;
	}

	bool SymbolEditors::forget(QWidget* page)
	{
		for (auto entry = m_editors.begin(); entry != m_editors.end(); ++entry)
			if (entry->second == page)
			{
				m_editors.erase(entry);
				if (m_window.activePage() == page)	// T-143: the dock shows the current sheet's properties again
					m_window.setActivePage(&m_window.sheetView());
				if (m_active == page)
				{
					m_active = nullptr;
					updateTab();
				}
				return true;
			}
		return false;
	}

	void SymbolEditors::close(SymbolEditor* editor)
	{
		if (!forget(editor))
			return;
		m_window.centreArea().removePage(editor);
		editor->deleteLater();
	}

	void SymbolEditors::closeAll()
	{
		for (SymbolEditor* editor : editors())
			close(editor);
		m_editors.clear();
	}

	bool SymbolEditors::confirmClose(SymbolEditor* editor)
	{
		if (!editor || !editor->isModified())
			return true;
		const Project& project = m_hub.session().context().project;
		const Definition* definition = project.definition(editor->definition());
		const QString name = definition ? localized(definition->name, uiLanguage()) : QString();
		const bool removes = editor->isCreated() && placementsOf(project, editor->definition()) == 0;
		m_window.centreArea().showPage(editor);
		QMessageBox box(QMessageBox::Warning, tr("Circuit Simulator"), removes ? tr("Save the new part %1?").arg(name) : tr("Save the changes to %1?").arg(name),
						QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, &m_window);
		box.setObjectName(QStringLiteral("symbolEditor.savePrompt"));
		box.setInformativeText(removes ? tr("Save keeps the part in the project. Discard removes it.")
									   : tr("Save keeps the changes in the project. Discard puts it back as it was when the editor opened or the project was last saved."));
		box.setDefaultButton(QMessageBox::Save);
		switch (box.exec())
		{
		case QMessageBox::Save:
			return true;	// the changes are in the project already
		case QMessageBox::Discard:
			return discard(editor);
		default:
			return false;
		}
	}

	bool SymbolEditors::confirmCloseAll()
	{
		for (SymbolEditor* editor : editors())
		{
			QPointer<SymbolEditor> alive(editor);
			if (alive && !confirmClose(alive))
				return false;
		}
		return true;
	}

	bool SymbolEditors::discard(SymbolEditor* editor)
	{
		if (!editor)
			return false;
		if (m_hub.session().context().simulating())
			m_hub.run(QStringLiteral("sim.stop"));
		QPointer<SymbolEditor> alive(editor);
		const bool ok = m_hub.run(QStringLiteral("symbol.discard"), { { QStringLiteral("definition"), editor->definition().toString(QUuid::WithoutBraces) } }).ok;
		if (ok && alive)
			alive->setCreated(false);	// put back as it was made, or removed (the editor then closes)
		updateTitles();
		return ok;
	}

	void SymbolEditors::setTheme(Theme::Kind theme)
	{
		m_theme = theme;
		for (SymbolEditor* editor : editors())
			editor->setTheme(theme);
	}

	void SymbolEditors::updateTitles()
	{
		const Project& project = m_hub.session().context().project;
		for (SymbolEditor* editor : editors())
			if (const Definition* part = project.definition(editor->definition()))
			{
				QString title = tr("Symbol: %1").arg(localized(part->name, uiLanguage()));
				if (editor->isModified())	// T-144, like the window title
					title += QLatin1Char('*');
				m_window.centreArea().setTitle(editor, title);
			}
	}

	void SymbolEditors::focusChanged(QWidget* now)
	{
		if (!now)
			return;	// another window has the focus
		SymbolEditor* focused = nullptr;
		for (QWidget* widget = now; widget && !focused; widget = widget->parentWidget())
			focused = qobject_cast<SymbolEditor*>(widget);
		for (const auto& [definition, editor] : m_editors)	// T-143: its pages in the Properties dock count as the editor
			if (!focused && editor && editor->panel() && (editor->panel() == now || editor->panel()->isAncestorOf(now)))
				focused = editor;
		if (focused)
		{
			m_active = focused;
			m_window.setActivePage(focused);
		}
		else if (!(m_ribbonArea && (m_ribbonArea == now || m_ribbonArea->isAncestorOf(now))))
			m_active = nullptr;
		updateTab();
		m_hub.refresh();
	}

	void SymbolEditors::updateTab()
	{
		if (!m_ribbon || !m_tab)
			return;
		const bool visible = m_active && !m_hub.session().context().simulating();
		if (m_ribbon->isTabVisible(m_tab) == visible)
			return;
		m_ribbon->setTabVisible(m_tab, visible);
		if (visible)
			m_ribbon->setCurrentTab(m_tab);
		m_hub.refresh();
	}
}
