// @file SettingsDialogs.cpp
// @brief SettingsDialog (the AppSettings editor in a dialog) and ProjectSettingsDialog.
#include "ui/SettingsDialogs.h"
#include "ui/AppSettingsStore.h"
#include "file/AppFolders.h"
#include "ui/UpdateNotice.h"
#include "AppSettings.h"
#include "ui/DynamicInputWidget.h"
#include "ui/SettingsWidget.h"
#include "ScriptEngine.h"
#include "ScriptsWidget.h"
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QKeySequenceEdit>
#include <QScrollArea>
#include <QStyle>
#include <QStyleOptionFrame>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <set>

namespace CircuitSimulator
{
	namespace
	{
		// On a mouse-button row's input widget and its capture field: the navigation command (T-094).
		const char* const kMouseCommandProperty = "mouseButtonCommand";
		// On the data folder row's input widget (T-147).
		const char* const kDataFolderProperty = "dataFolderInput";
		// On a key row's input widget (T-153): its field keeps the grid's width after a reset.
		const char* const kKeyFieldProperty = "keyFieldInput";
		// On an Updates row's input widget (T-223): "enabled" or "repository", its field's object name after a reset.
		const char* const kUpdateFieldProperty = "updateFieldInput";
		// On a wire colour row's input widget (T-233): the signal type, its field's object name after a reset.
		const char* const kColourFieldProperty = "wireColourInput";
		// On a wire colour field: its swatch follows the text (connected once).
		const char* const kColourWatchedProperty = "wireColourWatched";

		// The sheet theme the dialog's palette shows (light or dark): the default wire colours of the swatch.
		Theme::Kind paletteTheme(const QWidget& widget)
		{
			return widget.palette().color(QPalette::Window).lightness() < 128 ? Theme::Kind::Dark : Theme::Kind::Light;
		}

		// A swatch of `colour` for the colour button.
		QIcon swatch(const QColor& colour, const QColor& frame)
		{
			QPixmap pixmap(16, 16);
			pixmap.fill(Qt::transparent);
			QPainter painter(&pixmap);
			painter.setPen(frame);
			painter.setBrush(colour);
			painter.drawRect(QRect(0, 0, 15, 15));
			return QIcon(pixmap);
		}

		// A line edit's own width around `text` pixels of text: frame, the text margins and the cursor.
		int lineEditWidth(const QWidget& field, int text)
		{
			QStyleOptionFrame option;
			option.initFrom(&field);
			option.lineWidth = field.style()->pixelMetric(QStyle::PM_DefaultFrameWidth, &option, &field);
			constexpr int kTextMargins = 2 * 2 + 1;	// QLineEdit's horizontal margin on both sides, the cursor
			return field.style()->sizeFromContents(QStyle::CT_LineEdit, &option, QSize(text + kTextMargins, field.fontMetrics().height()), &field).width();
		}

		// The severity text of settings.erc and project.setSettings.
		QString ercSeverityName(ErcSeverity severity)
		{
			switch (severity)
			{
			case ErcSeverity::Off:
				return QStringLiteral("off");
			case ErcSeverity::Info:
				return QStringLiteral("info");
			case ErcSeverity::Warning:
				return QStringLiteral("warning");
			case ErcSeverity::Error:
				return QStringLiteral("error");
			}
			return QString();
		}
	}

	SettingsDialog::SettingsDialog(QWidget* parent, ScriptHost::ScriptEngine* scripting)
		: QDialog(parent)
		, m_scripting(scripting)
	{
		setObjectName("settingsDialog");
		setWindowTitle(tr("Settings"));
		AppSettingsStore::instance();	// its groups are what the editor shows
		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		m_editor = new AppSettings::UI::UI_AppSettingsEditor(this);
		m_editor->setObjectName("settingsDialog.editor");
		m_editor->setGroups(AppSettingsStore::instance().dialogGroups());
		layout->addWidget(m_editor);
		// The editor makes the rows of a group when it shows it (T-094: mouse-button capture fields).
		if (QScrollArea* area = m_editor->findChild<QScrollArea*>())
			m_rows = area->widget();
		if (m_rows)
			m_rows->installEventFilter(this);
		if (m_scripting)
			addScriptsPage();
		// The editor applied (Save) or discarded (Cancel) the values itself; after the Scripts page's Save.
		connect(m_editor, &AppSettings::UI::UI_AppSettingsEditor::saved, this, [this]() { done(QDialog::Accepted); });
		connect(m_editor, &AppSettings::UI::UI_AppSettingsEditor::cancelled, this, [this]() { done(QDialog::Accepted); });
		resize(760, 520);
	}

	void SettingsDialog::addScriptsPage()
	{
		QVBoxLayout* rows = m_editor->findChild<QVBoxLayout*>(QStringLiteral("settingsLayout"));
		QTreeWidget* groups = m_editor->findChild<QTreeWidget*>(QStringLiteral("group_treeWidget"));
		if (!rows || !groups)
			return;
		m_scripts = new ScriptHost::ScriptsWidget(m_editor);
		m_scripts->setObjectName(QStringLiteral("settings.scripts"));
		m_scripts->setApplyImmediately(false);
		m_scripts->setLockedVisible(false);
		m_scripts->setScripting(m_scripting);
		m_scripts->hide();
		rows->addWidget(m_scripts, 1);
		// The editor rebuilds its tree on every show; the Scripts group has no rows of its own.
		connect(groups, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* current) {
			showScriptsPage(current && !current->parent() && current->text(0) == AppSettingsStore::scriptsGroupName());
		});
		// After the editor saved valid values.
		connect(m_editor, &AppSettings::UI::UI_AppSettingsEditor::saved, this, [this]() {
			m_scripts->apply();
			AppSettingsStore::instance().setScriptSettings(m_scripting->userSettings());
		});
	}

	void SettingsDialog::showScriptsPage(bool shown)
	{
		if (!m_scripts)
			return;
		for (const char* name : { "scrollArea", "filter_lineEdit" })
			if (QWidget* widget = m_editor->findChild<QWidget*>(QString::fromLatin1(name)))
				widget->setVisible(!shown);
		if (shown)
			m_scripts->refresh();
		m_scripts->setVisible(shown);
	}

	bool SettingsDialog::eventFilter(QObject* watched, QEvent* event)
	{
		if (watched == m_rows && event->type() == QEvent::ChildAdded)
			watchRow(static_cast<QChildEvent*>(event)->child());
		if (watched->property(kDataFolderProperty).isValid() && event->type() == QEvent::ChildPolished)
			makeDataFolderField(static_cast<QChildEvent*>(event)->child());	// a reset replaced the field
		if (watched->property(kMouseCommandProperty).isValid())
		{
			if (event->type() == QEvent::ChildPolished)	// the field of a row reset (a new line edit)
				makeCaptureField(static_cast<QChildEvent*>(event)->child(), watched->property(kMouseCommandProperty).toString());
			else if (captureEvent(watched, event))
				return true;
		}
		if (watched->property(kUpdateFieldProperty).isValid() && event->type() == QEvent::ChildPolished)
			nameUpdateField(static_cast<QWidget*>(watched));	// a reset replaced the field
		if (watched->property(kColourFieldProperty).isValid() && event->type() == QEvent::ChildPolished)
			nameColourField(static_cast<QWidget*>(watched));	// a reset replaced the field
		if (watched->property(kKeyFieldProperty).isValid() && event->type() == QEvent::ChildPolished)
			sizeKeyField(static_cast<QWidget*>(watched));	// a reset replaced the field
		return QDialog::eventFilter(watched, event);
	}

	int SettingsDialog::keyFieldWidth(const QWidget& field)
	{
		return lineEditWidth(field, field.fontMetrics().horizontalAdvance(QString::fromLatin1(kKeyFieldSample)));
	}

	int SettingsDialog::mouseFieldWidth(const QWidget& field)
	{
		int widest = 0;
		for (const Qt::MouseButton button : { Qt::BackButton, Qt::ForwardButton, Qt::ExtraButton24 })
			widest = std::max(widest, field.fontMetrics().horizontalAdvance(AppSettingsStore::mouseButtonName(button)));
		return lineEditWidth(field, widest) + field.fontMetrics().height() + 4;	// the clear button
	}

	void SettingsDialog::makeKeyRow(QWidget* row, QWidget* input)
	{
		QHBoxLayout* layout = qobject_cast<QHBoxLayout*>(row->layout());
		QLabel* label = row->findChild<QLabel*>(QString(), Qt::FindDirectChildrenOnly);
		if (!layout || !label || input->property(kKeyFieldProperty).isValid())
			return;
		input->setProperty(kKeyFieldProperty, true);
		input->installEventFilter(this);
		input->setSizePolicy(QSizePolicy::Fixed, input->sizePolicy().verticalPolicy());
		sizeKeyField(input);
		label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
		layout->addStretch(1);	// spare width to the right of the reset button
		m_keyLabels.emplace_back(label);
		const int width = label->sizeHint().width();
		if (width > m_keyLabelWidth)
		{
			m_keyLabelWidth = width;
			for (const QPointer<QLabel>& other : m_keyLabels)
				if (other)
					other->setMinimumWidth(width);
		}
		else
			label->setMinimumWidth(m_keyLabelWidth);
	}

	void SettingsDialog::sizeKeyField(QWidget* input)
	{
		if (QKeySequenceEdit* keys = input->findChild<QKeySequenceEdit*>())
		{
			keys->setFixedWidth(keyFieldWidth(*keys));
			const auto showAll = [keys]() { keys->setToolTip(keys->keySequence().toString(QKeySequence::NativeText)); };
			showAll();
			if (!keys->property(kKeyFieldProperty).isValid())
			{
				keys->setProperty(kKeyFieldProperty, true);
				connect(keys, &QKeySequenceEdit::keySequenceChanged, keys, showAll);
			}
		}
		else if (QLineEdit* field = input->findChild<QLineEdit*>(QString(), Qt::FindDirectChildrenOnly))
			field->setFixedWidth(mouseFieldWidth(*field));
	}

	void SettingsDialog::watchRow(QObject* row)
	{
		AppSettings::UI::SettingsWidget* setting = qobject_cast<AppSettings::UI::SettingsWidget*>(row);
		if (setting && AppSettingsStore::instance().isDataFolderSetting(setting->getSetting()))
		{
			makeDataFolderRow(setting);
			return;
		}
		QString wireType;
		if (setting && AppSettingsStore::instance().isWireColourSetting(setting->getSetting(), &wireType))
		{
			makeColourRow(setting, wireType);
			return;
		}
		if (setting && (AppSettingsStore::instance().isUpdateCheckSetting(setting->getSetting())
						|| AppSettingsStore::instance().isUpdateRepositorySetting(setting->getSetting())))
		{
			makeUpdateRow(setting, AppSettingsStore::instance().isUpdateCheckSetting(setting->getSetting()));
			return;
		}
		AppSettings::UI::DynamicInputWidget* input = setting ? setting->findChild<AppSettings::UI::DynamicInputWidget*>() : nullptr;
		if (!input)
			return;
		const QString command = AppSettingsStore::instance().mouseButtonCommand(setting->getSetting());
		if (!command.isEmpty())
		{
			input->setProperty(kMouseCommandProperty, command);
			input->installEventFilter(this);
			makeCaptureField(input->findChild<QLineEdit*>(), command);
		}
		if (!command.isEmpty() || input->findChild<QKeySequenceEdit*>())
			makeKeyRow(setting, input);	// T-153
	}

	void SettingsDialog::makeDataFolderRow(QWidget* row)
	{
		AppSettings::UI::DynamicInputWidget* input = row->findChild<AppSettings::UI::DynamicInputWidget*>();
		QHBoxLayout* layout = qobject_cast<QHBoxLayout*>(row->layout());
		if (!input || !layout || input->property(kDataFolderProperty).isValid())
			return;
		input->setProperty(kDataFolderProperty, true);
		input->installEventFilter(this);
		makeDataFolderField(input->findChild<QLineEdit*>());
		QToolButton* browse = new QToolButton(row);
		browse->setObjectName("settings.dataFolder.browse");
		browse->setText(tr("Browse..."));
		browse->setToolTip(tr("Choose the data folder"));
		layout->insertWidget(layout->indexOf(input) + 1, browse);
		connect(browse, &QToolButton::clicked, this, [this, input]() {
			QLineEdit* field = input->findChild<QLineEdit*>();
			if (!field)
				return;
			const QString start = field->text().trimmed().isEmpty() ? AppFolders::userDataDirectory() : field->text().trimmed();
			const QString folder = QFileDialog::getExistingDirectory(this, tr("Data Folder"), start);
			if (!folder.isEmpty())
				field->setText(QDir::toNativeSeparators(folder));
		});
	}

	void SettingsDialog::makeUpdateRow(QWidget* row, bool checkbox)
	{
		AppSettings::UI::DynamicInputWidget* input = row->findChild<AppSettings::UI::DynamicInputWidget*>();
		QHBoxLayout* layout = qobject_cast<QHBoxLayout*>(row->layout());
		if (!input || !layout || input->property(kUpdateFieldProperty).isValid())
			return;
		input->setProperty(kUpdateFieldProperty, checkbox ? QStringLiteral("enabled") : QStringLiteral("repository"));
		input->installEventFilter(this);
		nameUpdateField(input);
		if (!checkbox)
		{
			m_repositoryRow = row;
			return;
		}
		if (!m_updates)
			return;
		QToolButton* check = new QToolButton(row);
		check->setObjectName("settings.updates.checkNow");
		check->setText(tr("Check now"));
		check->setToolTip(tr("Looks for a newer version now, also when the daily check is off or ran today."));
		QLabel* status = new QLabel(row);
		status->setObjectName("settings.updates.status");
		layout->insertWidget(layout->indexOf(input) + 1, check);
		layout->insertWidget(layout->indexOf(check) + 1, status, 1);
		UpdateChecker* checker = &m_updates->checker();
		const auto showResult = [status, checker](UpdateChecker::Result result) {
			switch (result)
			{
			case UpdateChecker::Result::Available:
				status->setText(tr("Version %1 is available.").arg(checker->available() ? checker->available()->version : QString()));
				break;
			case UpdateChecker::Result::UpToDate:
				status->setText(tr("You have the latest version (%1).").arg(checker->currentVersion()));
				break;
			case UpdateChecker::Result::Failed:
				status->setText(tr("The check failed: no connection, or no release found."));
				break;
			case UpdateChecker::Result::Busy:
				status->setText(tr("Checking..."));
				break;
			case UpdateChecker::Result::Disabled:
			case UpdateChecker::Result::NotDue:
				break;
			}
		};
		connect(checker, &UpdateChecker::checkFinished, status, showResult);
		connect(check, &QToolButton::clicked, this, [this, showResult]() {
			QLineEdit* field = m_repositoryRow ? m_repositoryRow->findChild<QLineEdit*>() : nullptr;
			const QString repository = field ? field->text().trimmed() : QString();
			if (!repository.isEmpty() && UpdateCheck::normalizeRepository(repository).isEmpty())
			{
				showResult(UpdateChecker::Result::Failed);
				return;
			}
			if (m_updates->checker().isChecking())
				return;
			showResult(UpdateChecker::Result::Busy);
			m_updates->checkNow(repository);	// checkFinished shows the result (at once with a fetcher that answers at once)
		});
	}

	void SettingsDialog::nameUpdateField(QWidget* input)
	{
		const QString which = input->property(kUpdateFieldProperty).toString();
		if (which == QLatin1String("enabled"))
		{
			if (QCheckBox* box = input->findChild<QCheckBox*>())
				box->setObjectName("settings.updates.enabled");
		}
		else if (QLineEdit* field = input->findChild<QLineEdit*>())
		{
			field->setObjectName("settings.updates.repository");
			field->setPlaceholderText(UpdateCheck::defaultRepository());
			field->setToolTip(tr("The GitHub repository whose latest release the update check looks at, as owner/name. Empty: %1.")
								  .arg(UpdateCheck::defaultRepository()));
		}
	}

	void SettingsDialog::makeColourRow(QWidget* row, const QString& type)
	{
		AppSettings::UI::DynamicInputWidget* input = row->findChild<AppSettings::UI::DynamicInputWidget*>();
		QHBoxLayout* layout = qobject_cast<QHBoxLayout*>(row->layout());
		if (!input || !layout || input->property(kColourFieldProperty).isValid())
			return;
		input->setProperty(kColourFieldProperty, type);
		input->installEventFilter(this);
		QToolButton* button = new QToolButton(row);
		button->setObjectName(QStringLiteral("settings.wireStyles.%1.colourButton").arg(type));
		button->setToolTip(tr("Choose the colour"));
		layout->insertWidget(layout->indexOf(input) + 1, button);
		connect(button, &QToolButton::clicked, this, [this, input, type]() {
			QLineEdit* field = input->findChild<QLineEdit*>();
			if (!field)
				return;
			const QString text = field->text().trimmed();
			const QColor current = AppSettingsStore::isColourText(text) ? QColor(text) : themeWireColour(Theme::get(paletteTheme(*this)), type);
			const QColor chosen = QColorDialog::getColor(current, this, tr("Wire Colour"));
			if (chosen.isValid())
				field->setText(chosen.name(QColor::HexRgb));
		});
		nameColourField(input);
	}

	void SettingsDialog::nameColourField(QWidget* input)
	{
		const QString type = input->property(kColourFieldProperty).toString();
		QLineEdit* field = input->findChild<QLineEdit*>();
		QWidget* row = input->parentWidget();
		QToolButton* button = row ? row->findChild<QToolButton*>(QStringLiteral("settings.wireStyles.%1.colourButton").arg(type)) : nullptr;
		if (!field || !button)
			return;
		const QColor fallback = themeWireColour(Theme::get(paletteTheme(*this)), type);
		field->setObjectName(QStringLiteral("settings.wireStyles.%1.colour").arg(type));
		field->setPlaceholderText(tr("Theme colour (%1)").arg(fallback.name(QColor::HexRgb)));
		field->setToolTip(tr("The colour of the wires of this signal type in edit mode, as #rrggbb. Empty: the theme's colour. "
							 "While simulating the wires show their live values."));
		const auto show = [button, field, fallback]() {
			const QString text = field->text().trimmed();
			const QColor colour = AppSettingsStore::isColourText(text) ? QColor(text) : fallback;
			button->setIcon(swatch(colour, button->palette().color(QPalette::WindowText)));
			button->setProperty("shownColour", colour.name(QColor::HexRgb));
		};
		show();
		if (!field->property(kColourWatchedProperty).isValid())
		{
			field->setProperty(kColourWatchedProperty, true);
			connect(field, &QLineEdit::textChanged, button, show);
		}
	}

	void SettingsDialog::makeDataFolderField(QObject* object)
	{
		QLineEdit* field = qobject_cast<QLineEdit*>(object);
		if (!field)
			return;
		field->setObjectName("settings.dataFolder");
		field->setPlaceholderText(QDir::toNativeSeparators(AppFolders::defaultUserDataDirectory()));
		field->setToolTip(tr("The folder of your projects: the Open and Save dialogs start there while no project file is open, "
							 "and File > Open Example lists the projects in its Examples subfolder. Empty: the default shown in grey. "
							 "Changing it does not move any file."));
		field->setClearButtonEnabled(true);
	}

	void SettingsDialog::makeCaptureField(QObject* object, const QString& command)
	{
		QLineEdit* field = qobject_cast<QLineEdit*>(object);
		if (!field || field->property(kMouseCommandProperty).isValid())
			return;
		field->setProperty(kMouseCommandProperty, command);
		field->setObjectName(QStringLiteral("settings.mouseButton.") + command);
		field->setPlaceholderText(tr("None"));	// T-153: the field is narrow; the tooltip says how
		field->setToolTip(tr("Click into the field and press the mouse button, for example a side button of the mouse. "
							 "The clear button or Delete removes it."));
		field->setClearButtonEnabled(true);
		field->setContextMenuPolicy(Qt::NoContextMenu);
		field->setAcceptDrops(false);
		field->setAttribute(Qt::WA_InputMethodEnabled, false);
		field->installEventFilter(this);
	}

	bool SettingsDialog::captureEvent(QObject* object, QEvent* event)
	{
		QLineEdit* field = qobject_cast<QLineEdit*>(object);
		if (!field)
			return false;
		switch (event->type())
		{
		case QEvent::MouseButtonPress:
		case QEvent::MouseButtonDblClick:
		case QEvent::MouseButtonRelease:
		{
			// The left button focuses the field (and works its clear button); a bindable button is captured.
			const QString name = AppSettingsStore::mouseButtonName(static_cast<QMouseEvent*>(event)->button());
			if (name.isEmpty())
				return false;
			if (event->type() != QEvent::MouseButtonRelease)
			{
				field->setFocus(Qt::MouseFocusReason);
				field->setText(name);
			}
			return true;
		}
		case QEvent::KeyPress:
			switch (static_cast<QKeyEvent*>(event)->key())
			{
			case Qt::Key_Delete:
			case Qt::Key_Backspace:
				field->clear();
				return true;
			case Qt::Key_Tab:
			case Qt::Key_Backtab:
			case Qt::Key_Escape:
			case Qt::Key_Return:
			case Qt::Key_Enter:
				return false;	// focus moves and the dialog's keys
			default:
				return true;	// no typing or pasting
			}
		default:
			return false;
		}
	}

	ProjectSettingsDialog::ProjectSettingsDialog(const Project& project, QWidget* parent)
		: QDialog(parent)
		, m_settings(project.settings)
	{
		setObjectName("projectSettingsDialog");
		setWindowTitle(tr("Project Settings"));
		QTabWidget* tabs = new QTabWidget(this);
		tabs->setObjectName("projectSettings.tabs");
		QWidget* general = new QWidget(tabs);
		QFormLayout* form = new QFormLayout(general);

		std::set<QString> standards{ m_settings.symbolStandard };
		for (const auto& entry : project.definitions())
			for (const auto& symbol : entry.second.symbols)
				standards.insert(symbol.first);
		m_standard = new QComboBox(general);
		m_standard->setObjectName("projectSettings.symbolStandard");
		for (const QString& standard : standards)
			m_standard->addItem(standard);
		m_standard->setCurrentText(m_settings.symbolStandard);
		form->addRow(tr("Symbol standard"), m_standard);

		m_grid = new QDoubleSpinBox(general);
		m_grid->setObjectName("projectSettings.gridMm");
		m_grid->setDecimals(2);
		m_grid->setRange(0.1, ProjectSettings::maxGridMm);
		m_grid->setSingleStep(0.5);
		m_grid->setSuffix(tr(" mm"));
		m_grid->setValue(m_settings.gridMm);
		m_shownGrid = m_grid->value();
		form->addRow(tr("Grid"), m_grid);

		m_step = new QDoubleSpinBox(general);
		m_step->setObjectName("projectSettings.simulationStepMs");
		m_step->setDecimals(3);
		m_step->setRange(0.001, ProjectSettings::maxSimulationStepMs);
		m_step->setSingleStep(0.5);
		m_step->setSuffix(tr(" ms"));
		m_step->setValue(m_settings.simulationStepMs);
		m_shownStep = m_step->value();
		form->addRow(tr("Simulation step"), m_step);

		m_prefix = new QCheckBox(tr("Show tags with the prefix sign (-Q1)"), general);
		m_prefix->setObjectName("projectSettings.tagPrefixSign");
		m_prefix->setChecked(m_settings.tags.prefixSign);
		form->addRow(QString(), m_prefix);

		// Same order as TagAspects.
		m_aspects = new QComboBox(general);
		m_aspects->setObjectName("projectSettings.tagAspects");
		m_aspects->addItem(tr("Where they differ from the sheet's"), QStringLiteral("auto"));
		m_aspects->addItem(tr("Always (=A1+S2-Q1)"), QStringLiteral("always"));
		m_aspects->addItem(tr("Never (tag only)"), QStringLiteral("never"));
		m_aspects->setCurrentIndex(int(m_settings.tags.aspects));
		form->addRow(tr("Function and location in tags"), m_aspects);

		m_sheetFormat = new QComboBox(general);
		m_sheetFormat->setObjectName("projectSettings.defaultSheetFormat");
		fillSheetFormats(m_sheetFormat, m_settings.defaultSheetFormat);
		form->addRow(tr("Sheet format of new sheets"), m_sheetFormat);
		tabs->addTab(general, tr("General"));

		// ERC: one row per check; the code's own severity is the first item.
		QWidget* erc = new QWidget(tabs);
		QVBoxLayout* ercLayout = new QVBoxLayout(erc);
		QLabel* intro = new QLabel(tr("Severity of each check. Off hides its findings; an ERC finding never blocks the simulation."), erc);
		intro->setWordWrap(true);
		ercLayout->addWidget(intro);
		QTableWidget* table = new QTableWidget(int(ercChecks().size()), 3, erc);
		table->setObjectName("projectSettings.erc");
		table->setHorizontalHeaderLabels({ tr("Check"), tr("Code"), tr("Severity") });
		table->verticalHeader()->hide();
		table->setEditTriggers(QAbstractItemView::NoEditTriggers);
		table->setSelectionMode(QAbstractItemView::NoSelection);
		int row = 0;
		for (const ErcCheck& check : ercChecks())
		{
			const QString code = QString::fromLatin1(check.code);
			table->setItem(row, 0, new QTableWidgetItem(tr(check.name)));
			table->setItem(row, 1, new QTableWidgetItem(code));
			QComboBox* severity = new QComboBox(table);
			severity->setObjectName(QStringLiteral("projectSettings.severity.") + code);
			severity->addItem(tr("Default (%1)").arg(severityName(check.severity)), QString());
			for (ErcSeverity item : { ErcSeverity::Off, ErcSeverity::Info, ErcSeverity::Warning, ErcSeverity::Error })
				severity->addItem(severityName(item), ercSeverityName(item));
			const auto found = m_settings.erc.find(code);
			severity->setCurrentIndex(found == m_settings.erc.end() ? 0 : severity->findData(ercSeverityName(found->second)));
			table->setCellWidget(row, 2, severity);
			m_severities.emplace_back(code, severity);
			++row;
		}
		table->resizeColumnsToContents();
		table->horizontalHeader()->setStretchLastSection(true);
		ercLayout->addWidget(table, 1);
		tabs->addTab(erc, tr("ERC"));

		QDialogButtonBox* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
		buttons->setObjectName("projectSettings.buttons");
		connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
		connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->addWidget(tabs);
		layout->addWidget(buttons);
	}

	QVariantMap ProjectSettingsDialog::changes() const
	{
		QVariantMap changed;
		if (m_standard->currentText() != m_settings.symbolStandard)
			changed.insert(QStringLiteral("symbolStandard"), m_standard->currentText());
		// Compared with the values as shown at the start (the spin boxes round to their decimals).
		if (m_grid->value() != m_shownGrid)
			changed.insert(QStringLiteral("gridMm"), m_grid->value());
		if (m_step->value() != m_shownStep)
			changed.insert(QStringLiteral("simulationStepMs"), m_step->value());
		if (m_prefix->isChecked() != m_settings.tags.prefixSign)
			changed.insert(QStringLiteral("tagPrefixSign"), m_prefix->isChecked());
		if (m_aspects->currentIndex() != int(m_settings.tags.aspects))
			changed.insert(QStringLiteral("tagAspects"), m_aspects->currentData());
		if (m_sheetFormat->currentData().toString() != m_settings.defaultSheetFormat)
			changed.insert(QStringLiteral("defaultSheetFormat"), m_sheetFormat->currentData());
		// The whole map (project.setSettings replaces it); codes the page does not list keep their override.
		std::map<QString, QString> erc;
		for (const auto& [code, severity] : m_settings.erc)
			erc[code] = ercSeverityName(severity);
		const std::map<QString, QString> before = erc;
		for (const auto& [code, combo] : m_severities)
		{
			const QString chosen = combo->currentData().toString();
			if (chosen.isEmpty())
				erc.erase(code);
			else
				erc[code] = chosen;
		}
		if (erc != before)
		{
			QVariantList records;
			for (const auto& [code, severity] : erc)
				records.append(QVariantMap{ { QStringLiteral("code"), code }, { QStringLiteral("severity"), severity } });
			changed.insert(QStringLiteral("erc"), records);
		}
		return changed;
	}

	const std::vector<ProjectSettingsDialog::ErcCheck>& ProjectSettingsDialog::ercChecks()
	{
		// The codes and own severities of Compile.h (T-108) and the parameter check (T-078).
		static const std::vector<ErcCheck> checks = {
			{ "erc.unconnectedPin", QT_TR_NOOP("Unconnected pin"), ErcSeverity::Warning },
			{ "erc.danglingWireEnd", QT_TR_NOOP("Dangling wire end"), ErcSeverity::Warning },
			{ "erc.requiredActionWithoutSource", QT_TR_NOOP("Action without a source"), ErcSeverity::Error },
			{ "erc.deviceSourceNotLinked", QT_TR_NOOP("Device source without a linked device"), ErcSeverity::Warning },	// T-215
			{ "erc.deviceWithoutDriver", QT_TR_NOOP("Device without a driver"), ErcSeverity::Warning },
			{ "erc.duplicateTag", QT_TR_NOOP("Duplicate tag"), ErcSeverity::Error },
			{ "erc.multipleDrivers", QT_TR_NOOP("Device with several drivers"), ErcSeverity::Error },
			{ "erc.terminalCollision", QT_TR_NOOP("Terminal designation used twice"), ErcSeverity::Error },
			{ "erc.tooManyContacts", QT_TR_NOOP("More contacts than the article offers"), ErcSeverity::Warning },
			{ "erc.coilWithoutContacts", QT_TR_NOOP("Coil without contacts"), ErcSeverity::Info },
			{ "erc.unusedDevice", QT_TR_NOOP("Unused device"), ErcSeverity::Info },
			{ "erc.unconnectedLabel", QT_TR_NOOP("Unconnected label"), ErcSeverity::Warning },
			{ "erc.singleNetLabel", QT_TR_NOOP("Net label without a partner"), ErcSeverity::Info },
			{ "erc.unpairedPageReference", QT_TR_NOOP("Page reference without a partner"), ErcSeverity::Warning },
			{ "erc.namedNetsJoined", QT_TR_NOOP("Differently named nets joined"), ErcSeverity::Warning },
			{ "erc.outsideFrame", QT_TR_NOOP("Element outside the frame"), ErcSeverity::Warning },
			{ "erc.signalSourceWithSupply", QT_TR_NOOP("Signal source on a supplied net"), ErcSeverity::Warning },	// T-219
			{ "erc.signalSourcesConflict", QT_TR_NOOP("Signal sources of different potentials joined"), ErcSeverity::Warning },
			{ "erc.logicMultipleDrivers", QT_TR_NOOP("Logic net with several outputs"), ErcSeverity::Error },	// T-196
			{ "erc.logicUndriven", QT_TR_NOOP("Logic net without an output"), ErcSeverity::Warning },
			{ "erc.orphanedParameterValue", QT_TR_NOOP("Orphaned parameter value"), ErcSeverity::Warning },
			{ "erc.parameterOutOfRange", QT_TR_NOOP("Parameter value outside its range"), ErcSeverity::Warning },	// I-040
		};
		return checks;
	}

	QString ProjectSettingsDialog::severityName(ErcSeverity severity)
	{
		switch (severity)
		{
		case ErcSeverity::Off:
			return tr("Off");
		case ErcSeverity::Info:
			return tr("Info");
		case ErcSeverity::Warning:
			return tr("Warning");
		case ErcSeverity::Error:
			return tr("Error");
		}
		return QString();
	}

	void ProjectSettingsDialog::fillSheetFormats(QComboBox* combo, const QString& current)
	{
		QStringList formats{ QStringLiteral("none") };
		for (int size = 4; size >= 0; --size)
			for (const char* orientation : { "landscape", "portrait" })
				formats.append(QStringLiteral("A%1-%2").arg(size).arg(QLatin1String(orientation)));
		for (const QString& format : formats)
			combo->addItem(sheetFormatName(format), format);
		if (combo->findData(current) < 0)
			combo->addItem(current, current);
		combo->setCurrentIndex(combo->findData(current));
	}

	QString ProjectSettingsDialog::sheetFormatName(const QString& format)
	{
		if (format == QLatin1String("none"))
			return tr("None (no paper)");
		const QString size = format.section(QLatin1Char('-'), 0, 0);
		if (format.endsWith(QLatin1String("-landscape")))
			return tr("%1 landscape").arg(size);
		if (format.endsWith(QLatin1String("-portrait")))
			return tr("%1 portrait").arg(size);
		return format;
	}
}
