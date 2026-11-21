// @file PagesPanel.h
// @brief The Pages panel (T-157; 06-ui-layout section 3, dock.pages): the pages of the document (render/PageRenderer.h
// documentPages() with the report pages) as a list to navigate, with Previous, Next and "Page n of N"; and the report
// page view, the centre tab that shows one report page (BOM, wire list).
#pragma once

#include "CircuitSimulator_base.h"
#include "render/PageRenderer.h"
#include "ui/ActionHub.h"
#include <QPointer>
#include <QWidget>
#include <functional>
#include <vector>

class QLabel;
class QTimer;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace CircuitSimulator
{
	// The document's pages in their order (documentPages() in the interface language, with the reports), one row each:
	// column 0 the page number, column 1 the title, column 2 the kind. Titles: a sheet of the root its name ("Sheet
	// <n>" when it has none); a sheet of a block "<block> / <sheet>" (kind Block; a block is listed once, whatever its
	// instances); a report page the report's name, with "(p/m)" when the report has more pages (kind Report). The
	// tooltip says "Page n of N: <title> (<kind>)".
	// The shown page (setShown, from the main window: the sheet of the active sheet view or the active report page) is
	// the current, selected row, scrolled into view; other centre tabs (an editor) select no row. Above the list: the
	// buttons "pages.previous" and "pages.next" (the actions view.previousPage and view.nextPage) and the label
	// "pages.indicator" ("Page n of N"; "N pages" while no page is shown). A click on a row, or moving the current row
	// with the keyboard (arrows, Page Up/Down, Home, End), opens that page through the opener.
	// Updates: on documentChanged (and a new project), coalesced into one rebuild per event loop pass while the panel is
	// visible; while hidden the pages are rebuilt when asked for (pages()).
	// Object names: "pages", the list "pages.list" (a QTreeWidget without root decoration).
	class CIRCUIT_SIMULATOR_API PagesPanel : public QWidget
	{
		Q_OBJECT
	public:
		enum Column
		{
			NumberColumn,
			TitleColumn,
			KindColumn
		};
		// What the centre shows: a sheet (block and sheet), a report page (the report's name and its 0-based page), or
		// neither (an editor).
		struct Shown
		{
			QUuid block;
			Id sheet = 0;
			QString report;
			int reportPage = -1;
		};

		explicit PagesPanel(ActionHub& hub, QWidget* parent = nullptr);
		~PagesPanel() override;

		// Opens page `index` (0-based) in the centre (MainWindow::showDocumentPage); false when it cannot.
		using Opener = std::function<bool(int index)>;
		void setOpener(Opener opener) { m_opener = std::move(opener); }

		QTreeWidget& list() const { return *m_list; }
		QLabel& indicator() const { return *m_indicator; }
		// The pages, rebuilt first when the document changed since.
		const std::vector<DocumentPage>& pages();
		int pageCount() { return int(pages().size()); }
		// The title and the kind of page `index` as listed; empty for no such page.
		QString title(int index);
		QString kind(int index);
		// The index of the page `shown` stands for; -1 when none.
		int indexOf(const Shown& shown);
		// The index of the shown page; -1 when the centre shows none.
		int currentIndex() { return indexOf(m_shown); }
		// What the centre shows now; selects its row and updates the indicator.
		void setShown(const Shown& shown);
		// Rebuilds the pages and the list now (normally deferred, see above).
		void refresh();
		// Opens page `index` through the opener; false without one or for no such page.
		bool open(int index);

	signals:
		// The pages were rebuilt (refresh()).
		void refreshed();

	protected:
		void showEvent(QShowEvent* event) override;

	private:
		void scheduleRefresh();
		// Selects the shown page's row and updates the indicator; with `refreshHub` the hub's enabled states too.
		void showCurrent(bool refreshHub);
		void rowChosen(QTreeWidgetItem* item);

		QPointer<ActionHub> m_hub;
		QTreeWidget* m_list = nullptr;
		QLabel* m_indicator = nullptr;
		QTimer* m_refreshTimer = nullptr;
		Opener m_opener;
		std::vector<DocumentPage> m_pages;
		std::vector<std::pair<QString, QString>> m_texts;	// per page: title and kind
		Shown m_shown;
		bool m_dirty = true;	// the document changed since the last rebuild
		bool m_syncing = false;	// the current row is set by the panel, not by the user
	};

	// One report page in the centre ("reportView"; MainWindow::showDocumentPage): the page as paintPage() draws it on
	// paper (print theme, footer "Page n of N"), scaled to fit the tab and centred on the window colour's darker shade.
	// The wheel and the keys Page Up and Page Down step through the document's pages (pageStep: -1 back, +1 on).
	class CIRCUIT_SIMULATOR_API ReportPageView : public QWidget
	{
		Q_OBJECT
	public:
		explicit ReportPageView(const ProjectSession& session, QWidget* parent = nullptr);

		// Shows `page` (a report page) as page `number` (1-based) of `count`.
		void setPage(const DocumentPage& page, int number, int count);
		const DocumentPage& page() const { return m_page; }
		int number() const { return m_number; }
		// The shown report's name and page (PagesPanel::Shown).
		QString reportName() const;

	signals:
		void pageStep(int step);

	protected:
		bool event(QEvent* event) override;	// ShortcutOverride: Page Up and Page Down page here
		void paintEvent(QPaintEvent* event) override;
		void wheelEvent(QWheelEvent* event) override;
		void keyPressEvent(QKeyEvent* event) override;

	private:
		const ProjectSession& m_session;
		DocumentPage m_page;
		int m_number = 0;
		int m_count = 0;
		int m_wheel = 0;	// angle delta not yet turned into a page step
	};
}
