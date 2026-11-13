// @file UpdateFromLibraryDialog.h
// @brief The update from library dialog (T-084; 01 rule 4, 06 section 4, 04 section 6): the embedded library
// definitions whose library has a newer revision, with its change notes; update or stay.
#pragma once

#include "commands/ProjectSession.h"
#include <QDialog>
#include <QStringList>
#include <QUuid>
#include <QVariantList>
#include <functional>

class QLabel;
class QPushButton;
class QTreeWidget;

namespace CircuitSimulator
{
	// Shows the entries of query.outdatedDefinitions, one checkable (checked) top-level item each: the definition's name
	// (from `project` in the UI language, else the entry's English name), the library's name and "revision -> offered";
	// below it one child item per change note ("Revision n: text" in the UI language, else English). Item data:
	// kDefinitionRole the id text, kOfferedRole the offered revision.
	// - Update runs `apply` with the checked ids (library.update, one undo step); success accepts the dialog, a refusal
	//   stays with its first diagnostic in the error label (MessagesPanel::messageText).
	// - Stay remembers each checked definition with its offered revision (stay()) and accepts the dialog: opening a
	//   project does not offer it again until its library has a newer revision.
	// - Close (Esc) changes nothing; the next opening asks again.
	// Without entries the intro says so; Update and Stay are disabled.
	// Object names: "dialog.updateFromLibrary", "updateFromLibrary.intro", "updateFromLibrary.list",
	// "updateFromLibrary.update", "updateFromLibrary.stay", "updateFromLibrary.close", "updateFromLibrary.error".
	class CIRCUIT_SIMULATOR_API UpdateFromLibraryDialog : public QDialog
	{
		Q_OBJECT
	public:
		static constexpr int kDefinitionRole = Qt::UserRole;
		static constexpr int kOfferedRole = Qt::UserRole + 1;

		using Apply = std::function<CommandResult(const QStringList& definitions)>;

		UpdateFromLibraryDialog(const Project& project, const QVariantList& outdated, Apply apply, QWidget* parent = nullptr);

		QTreeWidget& list() const { return *m_list; }
		// The id texts of the checked definitions, in list order.
		QStringList checkedDefinitions() const;

		// "Stay" (01 rule 4): remembered per definition and offered revision in `libraryStay.json` in the settings folder
		// (AppSettingsStore::directory), read again on every call. stayed() is true when `revision` is at most the one
		// remembered for `definition`.
		static bool stayed(const QUuid& definition, int revision);
		static void stay(const QUuid& definition, int revision);

	private:
		void update();
		void stayChecked();

		Apply m_apply;
		QTreeWidget* m_list = nullptr;
		QLabel* m_error = nullptr;
		QPushButton* m_update = nullptr;
		QPushButton* m_stay = nullptr;
	};
}
