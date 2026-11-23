// @file SheetFormatBox.cpp
// @brief SheetFormatBox: the Insert tab's sheet format dropdown (T-128).
#include "ui/SheetFormatBox.h"
#include "ui/SettingsDialogs.h"
#include <QComboBox>
#include <QLabel>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace CircuitSimulator
{
	SheetFormatBox::SheetFormatBox(ActionHub& hub, QWidget* parent)
		: QWidget(parent)
		, m_hub(hub)
	{
		setObjectName(QStringLiteral("ribbon.sheet.formatBox"));
		QLabel* caption = new QLabel(tr("Sheet format"), this);
		m_combo = new QComboBox(this);
		m_combo->setObjectName(QStringLiteral("ribbon.sheet.format"));
		m_combo->setToolTip(tr("Paper format of the current sheet; None has no frame."));
		m_combo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
		caption->setBuddy(m_combo);
		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(4, 0, 4, 0);
		layout->setSpacing(2);
		layout->addStretch(1);
		layout->addWidget(caption);
		layout->addWidget(m_combo);
		layout->addStretch(1);

		ProjectSettingsDialog::fillSheetFormats(m_combo, QStringLiteral("none"));
		connect(m_combo, &QComboBox::currentIndexChanged, this, [this]() {	// the user's choice only: refresh() blocks the signals
			const CommandContext& context = m_hub.session().context();
			const QString format = m_combo->currentData().toString();
			const Definition* block = context.project.definition(context.block);
			const Sheet* sheet = block ? block->sheet(context.sheet) : nullptr;
			if (sheet && sheet->format != format)
				m_hub.run(QStringLiteral("sheet.setFormat"), { { QStringLiteral("sheet"), qulonglong(context.sheet) }, { QStringLiteral("format"), format } });
			refresh();	// a refusal shows the sheet's format again
		});
		ProjectSession& session = m_hub.session();
		connect(&session, &ProjectSession::documentChanged, this, [this]() { refresh(); });
		connect(&session, &ProjectSession::commandFinished, this, [this]() { refresh(); });
		connect(&session, &ProjectSession::locationChanged, this, [this]() { refresh(); });
		connect(&session, &ProjectSession::modeChanged, this, [this]() { refresh(); });
		refresh();
	}

	void SheetFormatBox::refresh()
	{
		const CommandContext& context = m_hub.session().context();
		const Definition* block = context.project.definition(context.block);
		const Sheet* sheet = block ? block->sheet(context.sheet) : nullptr;
		const QString format = sheet ? sheet->format : QStringLiteral("none");
		const QSignalBlocker blocker(m_combo);
		int index = m_combo->findData(format);
		if (index < 0)	// a text that is no format: shown as it is
		{
			m_combo->addItem(format, format);
			index = m_combo->count() - 1;
		}
		m_combo->setCurrentIndex(index);
		setEnabled(sheet && sheet->kind == Sheet::Kind::Schematic && m_hub.isEnabled(QStringLiteral("sheet.setFormat")));
	}
}
