// @file BusTypeDialog.h
// @brief The bus type dialog (T-081; design-planning "Buses"): name and members (name, domain) of a new or an existing
// bus type; OK runs bus.define or bus.edit through a callback and stays open with the refusal shown when it fails.
#pragma once

#include "commands/CommandRegistry.h"
#include "model/Project.h"
#include <QDialog>
#include <functional>

class QLabel;
class QLineEdit;
class QTableWidget;

namespace CircuitSimulator
{
	// Modeless use: open() it and let OK apply. Fields: the name, a table of members (column 0 the name, column 1 a
	// combo box of knownDomains() shown by domainText()), Add and Remove (the selected rows) under the table. A new
	// bus type starts with one empty member row. OK calls `apply` with the trimmed name and the members as
	// [{name, domain}] (empty rows left out); on success the dialog is accepted, else the first diagnostic of the
	// result is shown in the error label (MessagesPanel::messageText) and the dialog stays open.
	// Object names: "dialog.busType", "busType.name", "busType.members", "busType.add", "busType.remove",
	// "busType.error", "busType.buttons".
	class CIRCUIT_SIMULATOR_API BusTypeDialog : public QDialog
	{
		Q_OBJECT
	public:
		using Apply = std::function<CommandResult(const QString& name, const QVariantList& members)>;

		// `bus`: the bus type to edit; nullptr for a new one.
		BusTypeDialog(const BusType* bus, Apply apply, QWidget* parent = nullptr);

		QString name() const;
		// [{name, domain}] in table order; rows with an empty name are left out.
		QVariantList members() const;
		// Appends a member row.
		void addMember(const QString& name = QString(), const QString& domain = QStringLiteral("electrical"));

		// The shown name of a domain key ("electrical" -> "Electrical"); the key itself for an unknown one.
		static QString domainText(const QString& domain);

	public slots:
		void accept() override;

	private:
		Apply m_apply;
		QLineEdit* m_name = nullptr;
		QTableWidget* m_members = nullptr;
		QLabel* m_error = nullptr;
	};
}
