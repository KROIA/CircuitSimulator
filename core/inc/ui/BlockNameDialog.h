// @file BlockNameDialog.h
// @brief Asks for the name of a new block (T-077): Create Block from Selection (block.fromSelection) and New Block
// (block.new) from the ribbon and the context menus.
#pragma once

#include "CircuitSimulator_base.h"
#include <QDialog>

class QLineEdit;
class QPushButton;

namespace CircuitSimulator
{
	// A modal dialog "dialog.blockName" with the name field "dialog.blockName.name" (the suggestion, selected) and the
	// buttons "dialog.blockName.ok" (enabled while the trimmed name is not empty and has no line break) and
	// "dialog.blockName.cancel". Esc and Cancel reject: the caller changes nothing.
	class CIRCUIT_SIMULATOR_API BlockNameDialog : public QDialog
	{
		Q_OBJECT
	public:
		BlockNameDialog(const QString& title, const QString& suggestion, QWidget* parent = nullptr);

		// The trimmed name.
		QString name() const;

		// Shows the dialog modally; the trimmed name, empty when it was cancelled.
		static QString ask(QWidget* parent, const QString& title, const QString& suggestion);

	private:
		QLineEdit* m_name = nullptr;
		QPushButton* m_ok = nullptr;
	};
}
