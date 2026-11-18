// @file RenumberDialog.cpp
// @brief RenumberDialog: device.renumber with a preview; dialog.renumber on the Tools tab (T-117).
#include "ui/RenumberDialog.h"
#include "ui/MessagesPanel.h"
#include "ui/Translations.h"
#include "RibbonWidget.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace CircuitSimulator
{
	namespace
	{
		constexpr int kMaxStart = 999999;	// device.renumber's limit
		constexpr int kPreviewHeight = 160;	// px of the preview list

		// The diagnostics of a refused command as one text.
		QString refusalText(const CommandResult& result)
		{
			QStringList lines;
			for (const Diagnostic& diagnostic : result.diagnostics)
				lines.append(MessagesPanel::messageText(diagnostic, false));
			return lines.isEmpty() ? RenumberDialog::tr("The renumbering was refused.") : lines.join(QLatin1Char('\n'));
		}
	}

	RenumberDialog::RenumberDialog(ActionHub& hub, QWidget* parent)
		: QDialog(parent)
		, m_hub(hub)
	{
		setObjectName(QStringLiteral("dialog.renumber"));
		setWindowTitle(tr("Renumber Devices"));
		const CommandContext& context = m_hub.session().context();
		const QString language = uiLanguage();
		const Definition* block = context.project.definition(context.block);
		const Sheet* sheet = block ? block->sheet(context.sheet) : nullptr;

		QVBoxLayout* layout = new QVBoxLayout(this);
		QFormLayout* form = new QFormLayout();
		m_scope = new QComboBox(this);
		m_scope->setObjectName(QStringLiteral("dialog.renumber.scope"));
		m_scope->addItem(sheet ? tr("Current sheet (%1)").arg(sheet->name) : tr("Current sheet"), QStringLiteral("sheet"));
		m_scope->addItem(block ? tr("Whole block (%1)").arg(localized(block->name, language)) : tr("Whole block"), QStringLiteral("block"));
		form->addRow(tr("Scope:"), m_scope);
		m_letters = new QLineEdit(this);
		m_letters->setObjectName(QStringLiteral("dialog.renumber.letters"));
		m_letters->setPlaceholderText(tr("All letter codes, or e.g. Q, K"));
		form->addRow(tr("Letter codes:"), m_letters);
		m_start = new QSpinBox(this);
		m_start->setObjectName(QStringLiteral("dialog.renumber.start"));
		m_start->setRange(0, kMaxStart);
		m_start->setValue(1);
		form->addRow(tr("Start number:"), m_start);
		layout->addLayout(form);
		layout->addWidget(new QLabel(tr("Tags that change:"), this));
		m_preview = new QListWidget(this);
		m_preview->setObjectName(QStringLiteral("dialog.renumber.preview"));
		m_preview->setMinimumHeight(kPreviewHeight);
		layout->addWidget(m_preview);
		m_message = new QLabel(this);
		m_message->setObjectName(QStringLiteral("dialog.renumber.message"));
		m_message->setWordWrap(true);
		m_message->hide();
		layout->addWidget(m_message);
		m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
		m_buttons->button(QDialogButtonBox::Ok)->setObjectName(QStringLiteral("dialog.renumber.ok"));
		m_buttons->button(QDialogButtonBox::Ok)->setText(tr("Renumber"));
		m_buttons->button(QDialogButtonBox::Cancel)->setObjectName(QStringLiteral("dialog.renumber.cancel"));
		layout->addWidget(m_buttons);
		connect(m_buttons, &QDialogButtonBox::accepted, this, &RenumberDialog::accept);
		connect(m_buttons, &QDialogButtonBox::rejected, this, &RenumberDialog::reject);

		connect(m_scope, &QComboBox::currentIndexChanged, this, [this]() { updatePreview(); });
		connect(m_letters, &QLineEdit::textChanged, this, [this]() { updatePreview(); });
		connect(m_start, &QSpinBox::valueChanged, this, [this]() { updatePreview(); });
		updatePreview();
	}

	QVariantMap RenumberDialog::arguments() const
	{
		QVariantMap arguments{ { QStringLiteral("scope"), m_scope->currentData().toString() }, { QStringLiteral("start"), m_start->value() } };
		if (!m_letters->text().trimmed().isEmpty())
			arguments.insert(QStringLiteral("letters"), m_letters->text().trimmed());
		return arguments;
	}

	void RenumberDialog::updatePreview()
	{
		// device.renumber on a scratch context: the result lists the changes, the session stays as it is.
		const CommandContext& context = m_hub.session().context();
		CommandContext scratch;
		scratch.project = context.project;
		scratch.block = context.block;
		scratch.sheet = context.sheet;
		const CommandResult result = m_hub.session().registry().run(QStringLiteral("device.renumber"), scratch, arguments());
		m_preview->clear();
		const QVariantList changes = result.ok ? result.data.toList() : QVariantList();
		for (const QVariant& entry : changes)
		{
			const QVariantMap change = entry.toMap();
			m_preview->addItem(tr("%1 → %2").arg(change.value(QStringLiteral("from")).toString(), change.value(QStringLiteral("to")).toString()));
		}
		if (!result.ok)
			showMessage(refusalText(result));
		else if (changes.isEmpty())
			showMessage(tr("Nothing to renumber."));
		else
			showMessage(QString());
		m_buttons->button(QDialogButtonBox::Ok)->setEnabled(!changes.isEmpty());
	}

	void RenumberDialog::showMessage(const QString& text)
	{
		m_message->setText(text);
		m_message->setVisible(!text.isEmpty());
	}

	void RenumberDialog::accept()
	{
		if (!m_buttons->button(QDialogButtonBox::Ok)->isEnabled())
			return;
		const CommandResult result = m_hub.run(QStringLiteral("device.renumber"), arguments());
		if (!result.ok)
		{
			showMessage(refusalText(result));
			return;
		}
		QDialog::accept();
	}

	void RenumberDialog::install(ActionHub& hub, QWidget* window, RibbonWidget::RibbonTab* tools)
	{
		hub.session().registry().add(
			{ QStringLiteral("dialog.renumber"),
			  QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Renumbers the device tags of the current sheet or block in reading order, with a preview; one undo step.")),
			  {}, CommandFlag::EditMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Renumber")), {},
			  QStringLiteral(":/icons/commands/dialog.renumber.svg") },
			[](const CommandContext& context) { return !context.project.root.isNull(); },
			[&hub, window](CommandContext&, const QVariantMap&) {
				if (window)
					if (RenumberDialog* open = window->findChild<RenumberDialog*>(QStringLiteral("dialog.renumber"), Qt::FindDirectChildrenOnly))
					{
						open->setObjectName(QString());	// until it is deleted, nothing finds it by name
						open->close();
					}
				RenumberDialog* dialog = new RenumberDialog(hub, window);
				dialog->setAttribute(Qt::WA_DeleteOnClose);
				dialog->open();
				return CommandResult();
			});
		if (!tools)
			return;
		RibbonWidget::RibbonButtonGroup* group = new RibbonWidget::RibbonButtonGroup(tr("Devices"), tools);
		if (QAction* action = hub.action(QStringLiteral("dialog.renumber")))
			(new RibbonWidget::RibbonButton(action, group))->setObjectName(QStringLiteral("ribbon.dialog.renumber"));
	}
}
