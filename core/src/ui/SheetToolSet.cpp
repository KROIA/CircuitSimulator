// @file SheetToolSet.cpp
// @brief SheetToolSet: the window's sheet tools, their commands and conditions, the move-mode commands, the part actions.
#include "ui/SheetToolSet.h"
#include "commands/ProjectSession.h"
#include "file/ProjectFile.h"
#include "model/Binding.h"
#include "ui/ActionHub.h"
#include "ui/BindTool.h"
#include "ui/InsertTools.h"
#include "ui/OperateTool.h"
#include "ui/SelectTool.h"
#include "ui/SheetView.h"
#include "ui/WireTool.h"
#include <QWidget>
#include <algorithm>
#include <utility>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;

		QString iconPath(const char* id)
		{
			return QStringLiteral(":/icons/commands/") + QString::fromLatin1(id) + QStringLiteral(".svg");
		}

		// The standard libraries of the session: its first libraries (the window adds them before any user library).
		std::vector<const Project*> standardLibraries(const ProjectSession& session)
		{
			const std::vector<Project>& libraries = session.context().libraries;
			const std::size_t count = std::size_t(standardLibraryPaths().size());
			std::vector<const Project*> standard;
			for (std::size_t k = 0; k < libraries.size() && k < count; ++k)
				standard.push_back(&libraries[k]);
			return standard;
		}
	}

	SheetToolSet::SheetToolSet(ProjectSession& session, ActionHub& hub)
		: m_session(session)
		, m_hub(hub)
		, m_operate(std::make_unique<OperateTool>(session))
		, m_select(std::make_unique<SelectTool>(hub))
		, m_wire(std::make_unique<WireTool>(hub))
		, m_place(std::make_unique<PlaceTool>(hub))
		, m_bind(std::make_unique<BindTool>(hub))
		, m_insert(std::make_unique<InsertTools>(hub))
	{
	}

	SheetToolSet::~SheetToolSet() = default;

	void SheetToolSet::addCommands(CommandRegistry& registry, std::function<SheetToolSet*()> tools, std::function<SheetView*()> view)
	{
		InsertTools::addCommands(registry, view, [tools]() { return tools()->m_insert.get(); });	// T-113
		registry.add({ QStringLiteral("tool.select"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Selects and moves parts and wires.")), {}, CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Select")),
					   QKeySequence(Qt::Key_V), iconPath("tool.select") },
					 {}, [tools, view](CommandContext&, const QVariantMap&) {
						 view()->setTool(tools()->m_select.get());
						 return CommandResult();
					 });
		registry.add({ QStringLiteral("tool.wire"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Draws wires.")), {}, CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Wire")), QKeySequence(Qt::Key_W),
					   iconPath("tool.wire") },
					 {}, [tools, view](CommandContext&, const QVariantMap&) {
						 view()->setTool(tools()->m_wire.get());
						 return CommandResult();
					 });
		registry.add({ QStringLiteral("tool.place"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Places parts of a definition (id or English name) with the mouse.")),
					   { { QStringLiteral("definition"), Type::Text, true, QStringLiteral("definition id or English name") } }, CommandFlag::EditMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Place Part")), {}, iconPath("tool.place") },
					 {}, [tools, view](CommandContext&, const QVariantMap& args) {
						 const QString definition = args.value(QStringLiteral("definition")).toString();
						 PlaceTool* place = tools()->m_place.get();
						 if (!place->setDefinition(definition))
						 {
							 CommandResult unknown;
							 unknown.ok = false;
							 unknown.diagnostics.push_back({ Diagnostic::Severity::Error, QStringLiteral("edit.unknownDefinition"), { definition }, {},
															 Diagnostic::Source::Command });
							 return unknown;
						 }
						 view()->setTool(place);
						 return CommandResult();
					 });
		// Bind (T-043): the tool armed with the given instance, else the only selected one.
		registry.add({ QStringLiteral("tool.bind"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Binds contacts to the device of a coil: armed with a coil or a contact.")),
					   { { QStringLiteral("instance"), Type::Element, false, QStringLiteral("instance id; default: the only selected instance") } },
					   CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Bind")), QKeySequence(Qt::Key_B), iconPath("tool.bind") },
					 {}, [tools, view](CommandContext& context, const QVariantMap& args) {
						 Id instance = Id(args.value(QStringLiteral("instance")).toULongLong());
						 if (!args.contains(QStringLiteral("instance")) && context.selection.size() == 1)
							 instance = context.selection.front();
						 BindTool* bind = tools()->m_bind.get();
						 if (!bind->setSource(instance))
						 {
							 CommandResult refused;
							 refused.ok = false;
							 refused.diagnostics.push_back({ Diagnostic::Severity::Error, QStringLiteral("edit.notBindable"), {}, {}, Diagnostic::Source::Command });
							 return refused;
						 }
						 bind->setSticky(false);
						 view()->setTool(bind);
						 return CommandResult();
					 });

		// Link Contacts... (T-162): the bind tool armed with the given pushbutton or switch, else the only selected one,
		// staying armed so that several separate contacts are linked one click each.
		registry.add({ QStringLiteral("tool.linkContacts"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Links separate contacts to a pushbutton or switch: click each contact.")),
					   { { QStringLiteral("instance"), Type::Element, false, QStringLiteral("instance id; default: the only selected instance") } },
					   CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Link Contacts...")), {}, iconPath("tool.bind") },
					 {}, [tools, view](CommandContext& context, const QVariantMap& args) {
						 Id instance = Id(args.value(QStringLiteral("instance")).toULongLong());
						 if (!args.contains(QStringLiteral("instance")) && context.selection.size() == 1)
							 instance = context.selection.front();
						 const Definition* block = context.project.definition(context.block);
						 const Instance* source = block ? block->instance(instance) : nullptr;
						 const Definition* part = source ? context.project.definitionOf(*source) : nullptr;
						 BindTool* bind = tools()->m_bind.get();
						 if (!part || !isManualDriver(*part) || !bind->setSource(instance))
						 {
							 CommandResult refused;
							 refused.ok = false;
							 refused.diagnostics.push_back({ Diagnostic::Severity::Error, QStringLiteral("edit.notLinkable"), {}, {}, Diagnostic::Source::Command });
							 return refused;
						 }
						 SheetView* current = view();
						 current->setTool(bind);
						 bind->setSticky(true);
						 current->toolStateChanged();
						 return CommandResult();
					 });

		// The component browser's name for tool.place (T-044).
		registry.add({ QStringLiteral("insert.part"), QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Places parts of a definition (id or English name) with the mouse; same as tool.place.")),
					   { { QStringLiteral("definition"), Type::Text, true, QStringLiteral("definition id or English name") } }, CommandFlag::EditMode,
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Insert Part")), {}, iconPath("tool.place") },
					 {}, [&registry](CommandContext& context, const QVariantMap& args) { return registry.run(QStringLiteral("tool.place"), context, args); });
	}

	void SheetToolSet::installActions(std::function<SheetView*()> view)
	{
		addMoveModeCommands(m_hub, *m_select, std::move(view));	// M; paste and duplicate follow the mouse (T-137, T-138)
		const auto projectOpen = [this]() { return !m_session.context().project.root.isNull(); };
		m_hub.setEnabledCondition(QStringLiteral("tool.wire"), projectOpen);
		m_hub.setEnabledCondition(QStringLiteral("tool.place"), projectOpen);
		m_hub.setHandler(QStringLiteral("tool.place"), [this](bool) {	// without a part: the last one again
			if (!m_place->definition().isNull())
				m_hub.run(QStringLiteral("tool.place"), { { "definition", m_place->definition().toString(QUuid::WithoutBraces) } });
		});
		// Bind and unbind follow the selection: one coil or contact; a bound contact among it.
		m_hub.setEnabledCondition(QStringLiteral("tool.bind"), [this]() {
			const CommandContext& context = m_session.context();
			const Definition* block = context.project.definition(context.block);
			const Instance* instance = block && context.selection.size() == 1 ? block->instance(context.selection.front()) : nullptr;
			return instance && bindRole(context.project, *instance) != BindRole::None;
		});
		// Link and unlink contacts (T-162): one pushbutton or switch with a device; unlink also needs a linked contact.
		const auto manualDriver = [this]() -> const Instance* {
			const CommandContext& context = m_session.context();
			const Definition* block = context.project.definition(context.block);
			const Instance* instance = block && context.selection.size() == 1 ? block->instance(context.selection.front()) : nullptr;
			const Definition* part = instance ? context.project.definitionOf(*instance) : nullptr;
			return part && isManualDriver(*part) && instance->device() != 0 ? instance : nullptr;
		};
		m_hub.setEnabledCondition(QStringLiteral("tool.linkContacts"), [manualDriver]() { return manualDriver() != nullptr; });
		// + and - (T-221): a selected pushbutton, switch or position switch gets a contact more or less; a selected AND,
		// OR, NAND or NOR gate an input (T-234).
		const auto contactListSelected = [this]() {
			const CommandContext& context = m_session.context();
			const Definition* block = context.project.definition(context.block);
			return block && std::any_of(context.selection.begin(), context.selection.end(), [&context, block](Id id) {
				const Instance* instance = block->instance(id);
				const Definition* part = instance ? context.project.definition(instance->definition) : nullptr;
				return part && (takesContactList(*part) || takesInputCount(*part));
			});
		};
		m_hub.setEnabledCondition(QStringLiteral("edit.addContact"), contactListSelected);
		m_hub.setEnabledCondition(QStringLiteral("edit.removeContact"), contactListSelected);
		m_hub.setEnabledCondition(QStringLiteral("edit.unlinkContacts"), [this, manualDriver]() {
			const Instance* instance = manualDriver();
			const CommandContext& context = m_session.context();
			const Definition* block = context.project.definition(context.block);
			return instance && block && !linkedInstances(context.project, *block, instance->id()).empty();
		});
		m_hub.setEnabledCondition(QStringLiteral("edit.unbind"), [this]() {
			const CommandContext& context = m_session.context();
			const Definition* block = context.project.definition(context.block);
			return block && std::any_of(context.selection.begin(), context.selection.end(), [&context, block](Id id) {
				const Instance* instance = block->instance(id);
				return instance && instance->device() != 0 && bindRole(context.project, *instance) == BindRole::Follower;
			});
		});
	}

	const std::vector<PlaceTool::PartAction>& SheetToolSet::createPartActions(QWidget& window)
	{
		for (const Project* library : standardLibraries(m_session))
		{
			std::vector<PlaceTool::PartAction> actions = PlaceTool::createPartActions(m_hub, *library, &window);
			m_partActions.insert(m_partActions.end(), actions.begin(), actions.end());
		}
		for (const PlaceTool::PartAction& part : m_partActions)
			window.addAction(part.action);
		return m_partActions;
	}

	void SheetToolSet::setTheme(Theme::Kind theme)
	{
		for (const Project* library : standardLibraries(m_session))
			PlaceTool::setPartIcons(m_partActions, *library, theme);
	}

	void SheetToolSet::followMode(const std::vector<SheetView*>& views, const SheetView* current, bool simulating)
	{
		// Every view operates while simulating; the current one last, as a tool may take the focus.
		std::vector<SheetView*> ordered = views;
		std::stable_partition(ordered.begin(), ordered.end(), [current](const SheetView* view) { return view != current; });
		for (SheetView* view : ordered)
			if (simulating)
				view->setTool(m_operate.get());
			else if (&view->tool() == m_operate.get())
				view->setTool(m_select.get());
	}

	SheetTool& SheetToolSet::modeTool(bool simulating)
	{
		if (simulating)
			return *m_operate;
		return *m_select;
	}

	bool SheetToolSet::isBindTool(const SheetTool& tool) const
	{
		return &tool == m_bind.get();
	}
}
