// @file NewPartDialog.h
// @brief The New Part dialog (dialog.newPart, T-119; 02 section 7a, D-045 Q6): name, the behaviour the part is built
// on, category and symbol standard; OK creates the part (part.new, one undo step) and opens it in the symbol editor.
#pragma once

#include "commands/ProjectSession.h"
#include <QDialog>
#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;

namespace CircuitSimulator
{
	// Object names: "dialog.newPart", "newPart.name" (English name), "newPart.behaviour" (the authorable behaviours of
	// behaviourInfos(), item data the key, shown in the UI language with the pin rule as tool tip), "newPart.category"
	// (editable; the categories of the project and the libraries, "custom" first), "newPart.standard" (IEC or ANSI: the
	// standard the editor opens with), "newPart.error", "newPart.buttons". OK with an empty name shows the error without a
	// command; otherwise it calls `apply`, and a refusal shows its first diagnostic (MessagesPanel::messageText) with the
	// dialog left open. On success the dialog is accepted.
	class CIRCUIT_SIMULATOR_API NewPartDialog : public QDialog
	{
		Q_OBJECT
	public:
		using Apply = std::function<CommandResult(const QString& name, const QString& behaviour, const QString& category, const QString& standard)>;

		NewPartDialog(const QStringList& categories, Apply apply, QWidget* parent = nullptr);

		QLineEdit& nameField() const { return *m_name; }
		QComboBox& behaviourBox() const { return *m_behaviour; }
		QComboBox& categoryBox() const { return *m_category; }
		QComboBox& standardBox() const { return *m_standard; }
		// Selects the behaviour `key` / standard; false when the box has no such item.
		bool setBehaviour(const QString& key);
		bool setStandard(const QString& standard);

	public slots:
		void accept() override;

	private:
		Apply m_apply;
		QLineEdit* m_name = nullptr;
		QComboBox* m_behaviour = nullptr;
		QComboBox* m_category = nullptr;
		QComboBox* m_standard = nullptr;
		QLabel* m_error = nullptr;
	};
}
