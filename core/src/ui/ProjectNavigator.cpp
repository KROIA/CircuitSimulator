// @file ProjectNavigator.cpp
// @brief ProjectNavigator: the project tree (sheets, blocks with where-used, parts, devices, bus types, unsupported
// items), its in-place update, opening through the main window, the context menu and the bus type dialog.
#include "ui/ProjectNavigator.h"
#include "model/Bus.h"
#include "model/Designation.h"
#include "model/SheetFormat.h"
#include "ui/BusTypeDialog.h"
#include "ui/MainWindow.h"
#include "ui/SheetView.h"
#include "ui/SymbolEditors.h"
#include "ui/Translations.h"
#include <QCollator>
#include <QDockWidget>
#include <QHeaderView>
#include <QJsonObject>
#include <QMenu>
#include <QPointer>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include <algorithm>
#include <map>
#include <optional>

namespace CircuitSimulator
{
	namespace
	{
		// Matches an item to its node across updates: the kind and this key.
		constexpr int kKeyRole = Qt::UserRole + 5;

		QString idText(const QUuid& id)
		{
			return id.toString(QUuid::WithoutBraces);
		}

		QUuid uuidOf(const QString& text)
		{
			return QUuid::fromString(text);
		}

		// The first schematic sheet of `definition`; 0 when none.
		Id firstSheet(const Definition& definition)
		{
			for (const Sheet& sheet : definition.sheets())
				if (sheet.kind == Sheet::Kind::Schematic)
					return sheet.id();
			return 0;
		}

		InstancePath pathOf(const QVariant& value)
		{
			InstancePath path;
			for (const QVariant& step : value.toList())
				path.push_back(Id(step.toULongLong()));
			return path;
		}

		// The location "sheet.column" of a part (D-045 Q2): the zone of its pins' centre (its origin without pins), as
		// the cross-references name it.
		QString locationOf(const Project& project, const Definition& block, const Sheet& sheet, const Instance& instance)
		{
			QPointF low;
			QPointF high;
			bool any = false;
			if (const Definition* part = project.definition(instance.definition))
				for (const PinDecl& pin : pinsOf(project, *part))
				{
					const QPointF at(instance.pinPosition(pin));
					low = any ? QPointF(std::min(low.x(), at.x()), std::min(low.y(), at.y())) : at;
					high = any ? QPointF(std::max(high.x(), at.x()), std::max(high.y(), at.y())) : at;
					any = true;
				}
			const QPointF point = any ? (low + high) / 2 : QPointF(instance.position);
			return referenceText(sheetNumberOf(block, sheet.id()), zoneOf(sheetLayout(project, block.id(), sheet.id()), point));
		}

		// Selects `element` of the view's sheet in edit mode, brings it into view (T-135) and pulses it (a device or part
		// row, T-116).
		void showElement(SheetView& view, ProjectSession& session, Id element)
		{
			view.bringIntoView({ element });
			view.attend(element);
			if (!session.context().simulating() && view.isCurrent())
				session.setSelection({ element });
		}

		void sortByText(std::vector<std::pair<QString, const Definition*>>& entries)
		{
			QCollator collator;
			collator.setNumericMode(true);
			collator.setCaseSensitivity(Qt::CaseInsensitive);
			std::stable_sort(entries.begin(), entries.end(), [&collator](const auto& a, const auto& b) { return collator.compare(a.first, b.first) < 0; });
		}
	}

	struct ProjectNavigator::Node
	{
		Kind kind = Kind::Section;
		QString key;		// unique among the node's siblings of the same kind
		QString id;			// kIdRole
		QString block;		// kBlockRole
		QVariantList path;	// kPathRole
		int section = -1;	// kSectionRole
		QString text;
		QString count;		// column 1
		QString toolTip;
		bool bold = false;
		bool editable = false;
		bool enabled = true;
		bool locked = false;	// a locked block (T-085): the lock icon
		std::vector<Node> children;
	};

	ProjectNavigator::ProjectNavigator(ActionHub& hub, QWidget* parent)
		: QWidget(parent)
		, m_hub(&hub)
	{
		setObjectName(QStringLiteral("project"));
		m_tree = new QTreeWidget(this);
		m_tree->setObjectName(QStringLiteral("project.tree"));
		m_tree->setColumnCount(2);
		m_tree->setHeaderLabels({ tr("Name"), tr("Uses") });
		m_tree->header()->setStretchLastSection(false);
		m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
		m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
		m_tree->setRootIsDecorated(true);
		m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
		m_tree->setEditTriggers(QAbstractItemView::EditKeyPressed);
		m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
		m_tree->setTabKeyNavigation(false);	// Tab moves between the panes (T-056)
		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->addWidget(m_tree);

		m_refreshTimer = new QTimer(this);
		m_refreshTimer->setSingleShot(true);
		m_refreshTimer->setInterval(0);
		connect(m_refreshTimer, &QTimer::timeout, this, &ProjectNavigator::refresh);

		connect(m_tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { open(item); });
		connect(m_tree, &QTreeWidget::itemChanged, this, &ProjectNavigator::renamed);
		connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &ProjectNavigator::showMenu);

		ProjectSession& session = hub.session();
		connect(&session, &ProjectSession::documentChanged, this, &ProjectNavigator::scheduleRefresh);
		connect(&session, &ProjectSession::locationChanged, this, &ProjectNavigator::scheduleRefresh);
		connect(&session, &ProjectSession::selectionChanged, this, &ProjectNavigator::followLocation);
		connect(&session, &ProjectSession::commandFinished, this, &ProjectNavigator::followLocation);
	}

	ProjectNavigator::~ProjectNavigator() = default;

	ProjectNavigator* ProjectNavigator::addDock(MainWindow& window, QDockWidget& tabWith)
	{
		QDockWidget* dock = new QDockWidget(tr("Project"), &window);
		dock->setObjectName(QStringLiteral("dock.project"));
		ProjectNavigator* navigator = new ProjectNavigator(window.actionHub(), dock);
		navigator->setLocator([&window](const QUuid& block, Id sheet, const InstancePath& path) { return window.showLocation(block, sheet, path); });
		dock->setWidget(navigator);
		window.addDockWidget(Qt::LeftDockWidgetArea, dock);
		window.tabifyDockWidget(&tabWith, dock);
		dock->hide();	// like the other panels at start

		// Insert > Bus Types (T-097): the panel's Bus types section, and the dialog for a first bus type.
		const QPointer<ProjectNavigator> shown(navigator);
		window.session().registry().add(
			{ QStringLiteral("bus.types"),
			  QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Shows the bus types in the Project panel; opens the dialog for a new one when the project has none.")),
			  {}, CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Bus Types")), {}, QStringLiteral(":/icons/commands/bus.types.svg") },
			[](const CommandContext& context) { return !context.project.root.isNull(); },
			[shown](CommandContext&, const QVariantMap&) {
				if (shown)
					shown->showBusTypes();
				return CommandResult();
			});
		return navigator;
	}

	BusTypeDialog* ProjectNavigator::showBusTypes()
	{
		if (QDockWidget* dock = qobject_cast<QDockWidget*>(parentWidget()))
		{
			dock->show();
			dock->raise();
		}
		refresh();
		QTreeWidgetItem* busTypes = section(Section::BusTypes);
		if (!busTypes)
			return nullptr;
		busTypes->setExpanded(true);
		m_tree->setCurrentItem(busTypes);
		m_tree->scrollToItem(busTypes);
		return busTypes->childCount() == 0 ? busTypeDialog() : nullptr;
	}

	QString ProjectNavigator::definitionName(const Definition& definition, const QString& language)
	{
		if (definition.kind() != Definition::Kind::Unknown)
			return localized(definition.name, language);
		const QJsonValue name = definition.raw.value(QStringLiteral("name"));
		QString text;
		if (name.isString())
			text = name.toString();
		else if (name.isObject())
		{
			LocalizedText texts;
			const QJsonObject object = name.toObject();
			for (auto it = object.begin(); it != object.end(); ++it)
				if (it.value().isString())
					texts[it.key()] = it.value().toString();
			text = localized(texts, language);
		}
		return text.trimmed().isEmpty() ? tr("Unsupported (%1)").arg(definition.unknownKind()) : text;
	}

	ProjectSession* ProjectNavigator::session() const
	{
		return m_hub ? &m_hub->session() : nullptr;
	}

	QTreeWidgetItem* ProjectNavigator::section(Section which) const
	{
		for (int k = 0; k < m_tree->topLevelItemCount(); ++k)
			if (QTreeWidgetItem* item = m_tree->topLevelItem(k); item->data(0, kSectionRole).toInt() == int(which))
				return item;
		return nullptr;
	}

	void ProjectNavigator::showEvent(QShowEvent* event)
	{
		QWidget::showEvent(event);
		if (m_dirty)
			refresh();
	}

	void ProjectNavigator::scheduleRefresh()
	{
		m_dirty = true;
		if (isVisible())
			m_refreshTimer->start();
	}

	void ProjectNavigator::followLocation()
	{
		const ProjectSession* current = session();
		if (current && (current->context().block != m_block || current->context().sheet != m_sheet))
			scheduleRefresh();
	}

	void ProjectNavigator::refresh()
	{
		m_refreshTimer->stop();
		m_dirty = false;
		const ProjectSession* current = session();
		if (!current)
			return;
		m_block = current->context().block;
		m_sheet = current->context().sheet;
		std::vector<Node> sections;
		build(sections);
		m_syncing = true;
		sync(nullptr, sections);
		m_syncing = false;
	}

	void ProjectNavigator::build(std::vector<Node>& sections) const
	{
		const CommandContext& context = session()->context();
		const Project& project = context.project;
		if (!project.definition(project.root))
			return;	// no project
		const QString language = uiLanguage();
		const auto sectionNode = [](Section which, const QString& title) {
			Node node;
			node.kind = Kind::Section;
			node.key = QString::number(int(which));
			node.section = int(which);
			node.text = title;
			return node;
		};

		// Sheets of the current block.
		Node sheets = sectionNode(Section::Sheets, tr("Sheets"));
		const Definition* block = project.definition(context.block);
		if (block && block->kind() == Definition::Kind::Block)
			for (const Sheet& sheet : block->sheets())
			{
				if (sheet.kind != Sheet::Kind::Schematic)
					continue;	// listed as unsupported
				Node node;
				node.kind = Kind::Sheet;
				node.key = node.id = QString::number(sheet.id());
				node.block = idText(block->id());
				node.text = sheet.name;
				node.bold = sheet.id() == context.sheet;
				node.editable = true;
				sheets.children.push_back(node);
			}
		sections.push_back(sheets);

		// Block definitions with their where-used rows; parts with their placements; unknown definitions.
		std::vector<std::pair<QString, const Definition*>> blocks;
		std::vector<std::pair<QString, const Definition*>> parts;
		std::vector<std::pair<QString, const Definition*>> unknown;
		std::map<QUuid, int> placements;
		for (const auto& [id, definition] : project.definitions())
		{
			for (const Sheet& sheet : definition.sheets())
				for (const Instance& instance : sheet.instances())
					++placements[instance.definition];
			const QString name = definitionName(definition, language);
			if (definition.kind() == Definition::Kind::Block && id != project.root)
				blocks.emplace_back(name, &definition);
			else if (definition.kind() == Definition::Kind::Part)
				parts.emplace_back(name, &definition);
			else if (definition.kind() == Definition::Kind::Unknown)
				unknown.emplace_back(name, &definition);
		}
		sortByText(blocks);
		sortByText(parts);
		sortByText(unknown);
		blocks.insert(blocks.begin(), std::make_pair(localized(project.definition(project.root)->name, language), project.definition(project.root)));

		Node definitions = sectionNode(Section::Blocks, tr("Blocks"));
		for (const auto& [name, definition] : blocks)
		{
			const bool root = definition->id() == project.root;
			Node node;
			node.kind = Kind::Block;
			node.key = node.id = idText(definition->id());
			node.text = name;
			node.editable = true;
			node.locked = definition->locked;
			if (root)
				node.count = tr("Root");
			else
			{
				const std::vector<InstancePath> paths = instancePathsOf(project, definition->id());
				node.count = QString::number(paths.size());
				for (const InstancePath& path : paths)
				{
					Node row;
					row.kind = Kind::WhereUsed;
					row.block = node.id;
					QStringList key;
					for (Id step : path)
					{
						row.path.append(qulonglong(step));
						key.append(QString::number(step));
					}
					row.key = key.join(QLatin1Char('/'));
					row.text = instancePathText(project, path);
					node.children.push_back(row);
				}
			}
			definitions.children.push_back(node);
		}
		sections.push_back(definitions);

		Node used = sectionNode(Section::Parts, tr("Parts in use"));
		for (const auto& [name, definition] : parts)
			if (const auto found = placements.find(definition->id()); found != placements.end())
			{
				Node node;
				node.kind = Kind::Part;
				node.key = node.id = idText(definition->id());
				node.text = name;
				node.count = QString::number(found->second);
				used.children.push_back(node);
			}
		sections.push_back(used);

		// Devices of the current block, by tag.
		Node devices = sectionNode(Section::Devices, tr("Devices"));
		if (block && block->kind() == Definition::Kind::Block)
		{
			std::vector<const Device*> sorted;
			for (const Device& device : block->devices())
				sorted.push_back(&device);
			QCollator collator;
			collator.setNumericMode(true);
			collator.setCaseSensitivity(Qt::CaseInsensitive);
			std::stable_sort(sorted.begin(), sorted.end(), [&collator](const Device* a, const Device* b) { return collator.compare(a->tag, b->tag) < 0; });
			for (const Device* device : sorted)
			{
				Node node;
				node.kind = Kind::Device;
				node.key = node.id = QString::number(device->id());
				node.block = idText(block->id());
				node.text = device->tag.isEmpty() ? QStringLiteral("#%1").arg(device->id()) : device->tag;
				// The article (C1): manufacturer and order number beside the tag; all of it in the tooltip.
				const DeviceArticle& article = device->article;
				const QString order = QStringList({ article.manufacturer, article.orderNumber }).join(QLatin1Char(' ')).trimmed();
				if (!order.isEmpty())
					node.text += QStringLiteral(" (") + order + QLatin1Char(')');
				QStringList tip;
				// The parts bound to it, in sheet order, then by position.
				Id firstSheet = 0;
				for (const Sheet& sheet : block->sheets())
				{
					std::vector<const Instance*> bound;
					for (const Instance& instance : sheet.instances())
						if (instance.device() == device->id())
							bound.push_back(&instance);
					std::stable_sort(bound.begin(), bound.end(), [](const Instance* a, const Instance* b) {
						return std::make_pair(a->position.x(), a->position.y()) < std::make_pair(b->position.x(), b->position.y());
					});
					for (const Instance* instance : bound)
					{
						if (firstSheet == 0)
							firstSheet = sheet.id();
						const Definition* part = project.definition(instance->definition);
						Node row;
						row.kind = Kind::DevicePart;
						row.key = row.id = QString::number(instance->id());
						row.block = node.block;
						row.text = part ? definitionName(*part, language) : tr("Missing part");
						row.count = locationOf(project, *block, sheet, *instance);
						node.children.push_back(row);
					}
				}
				node.count = QString::number(node.children.size());
				tip.append(tr("Designation: %1").arg(deviceDesignation(project, block->id(), firstSheet, device->id())));
				if (!device->function.isEmpty() || !device->location.isEmpty())
					tip.append(tr("Aspects: %1").arg((device->function.isEmpty() ? QString() : QLatin1Char('=') + device->function)
													  + (device->location.isEmpty() ? QString() : QLatin1Char('+') + device->location)));
				if (!article.manufacturer.isEmpty())
					tip.append(tr("Manufacturer: %1").arg(article.manufacturer));
				if (!article.orderNumber.isEmpty())
					tip.append(tr("Order number: %1").arg(article.orderNumber));
				if (!article.description.isEmpty())
					tip.append(tr("Description: %1").arg(article.description));
				node.toolTip = tip.join(QLatin1Char('\n'));
				devices.children.push_back(node);
			}
		}
		sections.push_back(devices);

		// Bus types by name (T-081), with their uses and members.
		Node buses = sectionNode(Section::BusTypes, tr("Bus types"));
		{
			std::vector<const BusType*> sorted;
			for (const BusType& bus : project.busTypes)
				sorted.push_back(&bus);
			QCollator collator;
			collator.setNumericMode(true);
			collator.setCaseSensitivity(Qt::CaseInsensitive);
			std::stable_sort(sorted.begin(), sorted.end(), [&collator](const BusType* a, const BusType* b) { return collator.compare(a->name, b->name) < 0; });
			for (const BusType* bus : sorted)
			{
				QStringList members;
				for (const BusMember& member : bus->members)
					members.append(member.name);
				Node node;
				node.kind = Kind::BusType;
				node.key = node.id = idText(bus->id);
				node.text = bus->name;
				node.count = QString::number(busTypeUses(project, bus->id));
				node.toolTip = members.join(QStringLiteral(", "));
				buses.children.push_back(node);
			}
		}
		sections.push_back(buses);

		// Unsupported: definitions and sheets of an unknown kind (kept unchanged, 04 section 5).
		Node unsupported = sectionNode(Section::Unsupported, tr("Unsupported"));
		const QString hint = tr("Made with a newer version; kept unchanged, but it cannot be opened or edited here.");
		for (const auto& [name, definition] : unknown)
		{
			Node node;
			node.kind = Kind::UnsupportedDefinition;
			node.key = node.id = idText(definition->id());
			node.text = name;
			node.count = definition->unknownKind();
			node.toolTip = hint;
			node.enabled = false;
			unsupported.children.push_back(node);
		}
		for (const auto& [name, definition] : blocks)
			for (const Sheet& sheet : definition->sheets())
				if (sheet.kind == Sheet::Kind::Unknown)
				{
					Node node;
					node.kind = Kind::UnsupportedSheet;
					node.id = QString::number(sheet.id());
					node.block = idText(definition->id());
					node.key = node.block + QLatin1Char('/') + node.id;
					node.text = name + QStringLiteral(" / ") + sheet.name;
					node.count = sheet.unknownKind();
					node.toolTip = hint;
					node.enabled = false;
					unsupported.children.push_back(node);
				}
		if (!unsupported.children.empty())
			sections.push_back(unsupported);
	}

	void ProjectNavigator::sync(QTreeWidgetItem* parent, const std::vector<Node>& nodes)
	{
		QTreeWidgetItem* holder = parent ? parent : m_tree->invisibleRootItem();
		for (std::size_t index = 0; index < nodes.size(); ++index)
		{
			const Node& node = nodes[index];
			const int at = int(index);
			int found = -1;
			for (int k = at; k < holder->childCount() && found < 0; ++k)
			{
				const QTreeWidgetItem* child = holder->child(k);
				if (child->data(0, kKindRole).toInt() == int(node.kind) && child->data(0, kKeyRole).toString() == node.key)
					found = k;
			}
			QTreeWidgetItem* item = nullptr;
			bool created = false;
			if (found == at)
				item = holder->child(at);
			else if (found > at)
			{
				const bool expanded = holder->child(found)->isExpanded();
				item = holder->takeChild(found);
				holder->insertChild(at, item);
				item->setExpanded(expanded);
			}
			else
			{
				item = new QTreeWidgetItem;
				item->setData(0, kKindRole, int(node.kind));
				item->setData(0, kKeyRole, node.key);
				holder->insertChild(at, item);
				created = true;
			}

			Qt::ItemFlags flags = Qt::ItemIsSelectable;
			if (node.enabled)
				flags |= Qt::ItemIsEnabled;
			if (node.editable)
				flags |= Qt::ItemIsEditable;
			if (item->flags() != flags)
				item->setFlags(flags);
			if (item->text(0) != node.text)
				item->setText(0, node.text);
			if (item->text(1) != node.count)
				item->setText(1, node.count);
			if (item->toolTip(0) != node.toolTip)
				item->setToolTip(0, node.toolTip);
			if (item->data(0, kIdRole).toString() != node.id)
				item->setData(0, kIdRole, node.id);
			if (item->data(0, kBlockRole).toString() != node.block)
				item->setData(0, kBlockRole, node.block);
			if (item->data(0, kPathRole).toList() != node.path)
				item->setData(0, kPathRole, node.path);
			if (node.section >= 0 && item->data(0, kSectionRole).toInt() != node.section)
				item->setData(0, kSectionRole, node.section);
			const bool bold = node.bold || node.kind == Kind::Section;
			if (item->font(0).bold() != bold)
			{
				QFont font = item->font(0);
				font.setBold(bold);
				item->setFont(0, font);
			}
			if (item->icon(0).isNull() == node.locked)
				item->setIcon(0, node.locked ? ActionHub::iconFor(QStringLiteral(":/icons/commands/block.lock.svg")) : QIcon());
			sync(item, node.children);
			if (created && node.kind == Kind::Section)
				item->setExpanded(true);
		}
		while (holder->childCount() > int(nodes.size()))
			delete holder->takeChild(holder->childCount() - 1);
	}

	QTreeWidgetItem* ProjectNavigator::findItem(Kind kind, const QString& id) const
	{
		for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
			if ((*it)->data(0, kKindRole).toInt() == int(kind) && (*it)->data(0, kIdRole).toString() == id)
				return *it;
		return nullptr;
	}

	bool ProjectNavigator::open(QTreeWidgetItem* item)
	{
		const ProjectSession* current = session();
		if (item && Kind(item->data(0, kKindRole).toInt()) == Kind::BusType)
			return busTypeDialog(item->data(0, kIdRole).toString()) != nullptr;
		if (!item || !current || !m_locator || !(item->flags() & Qt::ItemIsEnabled))
			return false;
		const CommandContext& context = current->context();
		const Project& project = context.project;
		const Kind kind = Kind(item->data(0, kKindRole).toInt());
		const QString id = item->data(0, kIdRole).toString();
		switch (kind)
		{
		case Kind::Sheet:
		{
			const QUuid block = uuidOf(item->data(0, kBlockRole).toString());
			const Definition* definition = project.definition(block);
			const Sheet* sheet = definition ? definition->sheet(Id(id.toULongLong())) : nullptr;
			if (!sheet || sheet->kind != Sheet::Kind::Schematic)
				return false;
			return m_locator(block, sheet->id(), block == context.block ? context.instancePath : InstancePath()) != nullptr;
		}
		case Kind::Block:
		case Kind::WhereUsed:
		{
			const QUuid block = uuidOf(kind == Kind::Block ? id : item->data(0, kBlockRole).toString());
			const Definition* definition = project.definition(block);
			const Id sheet = definition && definition->kind() == Definition::Kind::Block ? firstSheet(*definition) : 0;
			if (sheet == 0)
				return false;
			return m_locator(block, sheet, kind == Kind::WhereUsed ? pathOf(item->data(0, kPathRole)) : InstancePath()) != nullptr;
		}
		case Kind::Device:
		case Kind::DevicePart:
		{
			const QUuid block = uuidOf(item->data(0, kBlockRole).toString());
			const Definition* definition = project.definition(block);
			if (!definition)
				return false;
			// A device: its first part (the first row); a part row: that part.
			const QTreeWidgetItem* row = kind == Kind::Device ? item->child(0) : item;
			const Id element = row ? Id(row->data(0, kIdRole).toString().toULongLong()) : 0;
			for (const Sheet& sheet : definition->sheets())
				if (sheet.kind == Sheet::Kind::Schematic
					&& std::any_of(sheet.instances().begin(), sheet.instances().end(), [element](const Instance& placed) { return placed.id() == element; }))
				{
					SheetView* view = m_locator(block, sheet.id(), block == context.block ? context.instancePath : InstancePath());
					if (view && m_hub)
						showElement(*view, m_hub->session(), element);
					return view != nullptr;
				}
			return false;
		}
		default:
			return false;	// sections, parts and unsupported items
		}
	}

	void ProjectNavigator::renamed(QTreeWidgetItem* item, int column)
	{
		ProjectSession* current = session();
		if (m_syncing || column != 0 || !current || !m_hub)
			return;
		const Kind kind = Kind(item->data(0, kKindRole).toInt());
		const QString id = item->data(0, kIdRole).toString();
		const Project& project = current->context().project;
		const QString name = item->text(0).trimmed();
		QString was;
		if (kind == Kind::Sheet)
		{
			const Definition* block = project.definition(uuidOf(item->data(0, kBlockRole).toString()));
			const Sheet* sheet = block ? block->sheet(Id(id.toULongLong())) : nullptr;
			if (!sheet)
				return;
			was = sheet->name;
		}
		else if (kind == Kind::Block)
		{
			const Definition* block = project.definition(uuidOf(id));
			if (!block)
				return;
			was = definitionName(*block, uiLanguage());
		}
		else
			return;
		if (name == was)
			return;
		bool ok = false;
		if (!name.isEmpty())
		{
			if (kind == Kind::Sheet)
				ok = m_hub->run(QStringLiteral("sheet.rename"), { { "sheet", qulonglong(id.toULongLong()) }, { "name", name } }).ok;
			else
				ok = m_hub->run(QStringLiteral("block.rename"), { { "definition", id }, { "name", name } }).ok;
		}
		if (!ok)
		{
			m_syncing = true;	// put the name back
			item->setText(0, was);
			m_syncing = false;
		}
	}

	void ProjectNavigator::editName(Kind kind, const QString& id)
	{
		refresh();
		if (QTreeWidgetItem* item = findItem(kind, id))
		{
			for (QTreeWidgetItem* parent = item->parent(); parent; parent = parent->parent())
				parent->setExpanded(true);
			m_tree->setCurrentItem(item);
			m_tree->scrollToItem(item);
			if (isVisible())
				m_tree->editItem(item, 0);
		}
	}

	QMenu* ProjectNavigator::contextMenu(QTreeWidgetItem* item)
	{
		QMenu* menu = new QMenu(this);
		menu->setObjectName(QStringLiteral("project.menu"));
		ProjectSession* current = session();
		if (!current || !m_hub)
			return menu;
		const Project& project = current->context().project;
		const Kind kind = item ? Kind(item->data(0, kKindRole).toInt()) : Kind::Section;
		const QString id = item ? item->data(0, kIdRole).toString() : QString();
		const Definition* definition = (kind == Kind::Block || kind == Kind::Part) ? project.definition(uuidOf(id)) : nullptr;
		const bool root = definition && definition->id() == project.root;
		const bool openable = item && (item->flags() & Qt::ItemIsEnabled)
			&& (kind == Kind::Sheet || kind == Kind::Block || kind == Kind::WhereUsed || kind == Kind::Device || kind == Kind::DevicePart);

		const auto add = [menu](const QString& name, const QString& text, bool enabled) {
			QAction* action = menu->addAction(text);
			action->setObjectName(QStringLiteral("project.menu.") + name);
			action->setEnabled(enabled);
			return action;
		};
		// The actions keep the kind and id, not the item: an update may replace it while the menu is open.
		QAction* open = add(QStringLiteral("open"), tr("Open"), openable);
		connect(open, &QAction::triggered, this, [this, kind, id]() { this->open(findItem(kind, id)); });
		menu->addSeparator();
		QAction* newSheet = add(QStringLiteral("newSheet"), tr("New Sheet"), current->isEnabled(QStringLiteral("sheet.add")));
		connect(newSheet, &QAction::triggered, this, [this]() {
			const CommandResult result = m_hub->run(QStringLiteral("sheet.add"));
			if (result.ok)
				editName(Kind::Sheet, QString::number(result.data.toULongLong()));
		});
		QAction* newBlock = add(QStringLiteral("newBlock"), tr("New Block"), current->isEnabled(QStringLiteral("block.new")));
		connect(newBlock, &QAction::triggered, this, [this]() {
			// "Block <n>" with the lowest n no definition has as English name; the user renames it in place.
			const Project& now = m_hub->session().context().project;
			QString name;
			for (int n = 1; name.isEmpty(); ++n)
			{
				const QString candidate = QStringLiteral("Block %1").arg(n);
				const auto& all = now.definitions();
				if (std::none_of(all.begin(), all.end(), [&candidate](const auto& entry) { return localized(entry.second.name, QStringLiteral("en")) == candidate; }))
					name = candidate;
			}
			const CommandResult result = m_hub->run(QStringLiteral("block.new"), { { "name", name } });
			if (result.ok)
				editName(Kind::Block, result.data.toString());
		});
		menu->addSeparator();
		const bool renamable = (kind == Kind::Sheet && current->isEnabled(QStringLiteral("sheet.rename")))
			|| (kind == Kind::Block && current->isEnabled(QStringLiteral("block.rename")));
		QAction* rename = add(QStringLiteral("rename"), tr("Rename"), renamable);
		connect(rename, &QAction::triggered, this, [this, kind, id]() {
			if (QTreeWidgetItem* target = findItem(kind, id))
			{
				m_tree->setCurrentItem(target);
				m_tree->editItem(target, 0);
			}
		});
		const bool deletable = (kind == Kind::Sheet && current->isEnabled(QStringLiteral("sheet.delete")))
			|| (kind == Kind::Block && !root && current->isEnabled(QStringLiteral("definition.delete")))
			|| (kind == Kind::BusType && current->isEnabled(QStringLiteral("bus.delete")));
		QAction* remove = add(QStringLiteral("delete"), tr("Delete"), deletable);
		connect(remove, &QAction::triggered, this, [this, kind, id]() {
			if (kind == Kind::Sheet)
				m_hub->run(QStringLiteral("sheet.delete"), { { "sheet", qulonglong(id.toULongLong()) } });
			else if (kind == Kind::BusType)
				m_hub->run(QStringLiteral("bus.delete"), { { "id", id } });	// refused while used: edit.busTypeInUse
			else
				m_hub->run(QStringLiteral("definition.delete"), { { "definition", id } });
		});
		menu->addSeparator();
		QAction* whereUsed = add(QStringLiteral("whereUsed"), tr("Where Used"), kind == Kind::Block && !root);
		connect(whereUsed, &QAction::triggered, this, [this, kind, id]() {
			refresh();
			if (QTreeWidgetItem* target = findItem(kind, id))
			{
				target->setExpanded(true);
				QTreeWidgetItem* first = target->childCount() > 0 ? target->child(0) : target;
				m_tree->setCurrentItem(first);
				m_tree->scrollToItem(first);
			}
		});
		// Lock or Unlock (I-011) the block of a definition or where-used row, whichever changes it; a library definition
		// is read-only (block.lock and block.unlock are refused there: edit.readOnlyDefinition).
		const QString lockId = kind == Kind::WhereUsed && item ? item->data(0, kBlockRole).toString() : id;
		const Definition* lockable = (kind == Kind::Block || kind == Kind::WhereUsed) ? project.definition(uuidOf(lockId)) : nullptr;
		const bool unlock = lockable && lockable->locked;
		const QString lockCommand = unlock ? QStringLiteral("block.unlock") : QStringLiteral("block.lock");
		const bool canLock = lockable && lockable->kind() == Definition::Kind::Block && lockable->id() != project.root && !lockable->readOnly()
			&& current->isEnabled(lockCommand);
		QAction* lock = add(unlock ? QStringLiteral("unlock") : QStringLiteral("lock"), unlock ? tr("Unlock") : tr("Lock"), canLock);
		connect(lock, &QAction::triggered, this, [this, lockId, lockCommand]() { m_hub->run(lockCommand, { { "definition", lockId } }); });
		// Make Local Copy comes with T-082: enabled once its command is registered, for a definition from a library
		// (a block, a part, or the block of a where-used row, T-097).
		const QString makeLocalId = QString::fromLatin1(kMakeLocalCommand);
		const Definition* local = kind == Kind::WhereUsed ? lockable : definition;
		const QString localId = kind == Kind::WhereUsed ? lockId : id;
		const bool canMakeLocal = local && local->id() != project.root && local->readOnly() && current->registry().info(makeLocalId)
			&& current->isEnabled(makeLocalId);
		QAction* makeLocal = add(QStringLiteral("makeLocal"), tr("Make Local Copy"), canMakeLocal);
		connect(makeLocal, &QAction::triggered, this, [this, localId, makeLocalId]() { m_hub->run(makeLocalId, { { "definition", localId } }); });
		menu->addSeparator();
		QAction* newBus = add(QStringLiteral("newBusType"), tr("New Bus Type..."), current->isEnabled(QStringLiteral("bus.define")));
		connect(newBus, &QAction::triggered, this, [this]() { busTypeDialog(); });
		QAction* editBus = add(QStringLiteral("editBusType"), tr("Edit Bus Type..."), kind == Kind::BusType && current->isEnabled(QStringLiteral("bus.edit")));
		connect(editBus, &QAction::triggered, this, [this, id]() { busTypeDialog(id); });
		SymbolEditors::addMenuEntry(*menu, *m_hub, definition);	// T-118
		return menu;
	}

	BusTypeDialog* ProjectNavigator::busTypeDialog(const QString& id)
	{
		ProjectSession* current = session();
		if (!current || !m_hub)
			return nullptr;
		std::optional<BusType> was;	// a copy: the project changes under the open dialog
		if (!id.isEmpty())
		{
			const BusType* bus = current->context().project.busType(uuidOf(id));
			if (!bus)
				return nullptr;
			was = *bus;
		}
		const auto apply = [this, was](const QString& name, const QVariantList& members) -> CommandResult {
			if (!m_hub)
				return CommandResult{ false };
			CommandResult result;
			QString shown;
			if (!was)
			{
				result = m_hub->run(QStringLiteral("bus.define"), { { "name", name }, { "members", members } });
				shown = result.data.toMap().value(QStringLiteral("id")).toString();
			}
			else
			{
				// Only what changed, so an unchanged OK is no undo step.
				QVariantList before;
				for (const BusMember& member : was->members)
					before.append(QVariantMap{ { QStringLiteral("name"), member.name }, { QStringLiteral("domain"), member.domain } });
				QVariantMap arguments{ { "id", idText(was->id) } };
				if (name != was->name)
					arguments.insert(QStringLiteral("name"), name);
				if (members != before)
					arguments.insert(QStringLiteral("members"), members);
				if (arguments.size() > 1)
					result = m_hub->run(QStringLiteral("bus.edit"), arguments);
				shown = idText(was->id);
			}
			if (result.ok)
			{
				refresh();
				if (QTreeWidgetItem* item = findItem(Kind::BusType, shown))
				{
					m_tree->setCurrentItem(item);
					m_tree->scrollToItem(item);
				}
			}
			return result;
		};
		BusTypeDialog* dialog = new BusTypeDialog(was ? &*was : nullptr, apply, this);
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->open();
		return dialog;
	}

	void ProjectNavigator::showMenu(const QPoint& at)
	{
		QTreeWidgetItem* item = m_tree->itemAt(at);
		if (item)
			m_tree->setCurrentItem(item);
		QPointer<QMenu> menu = contextMenu(item);
		menu->exec(m_tree->viewport()->mapToGlobal(at));
		delete menu.data();
	}
}
