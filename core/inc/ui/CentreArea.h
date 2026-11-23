// @file CentreArea.h
// @brief CentreArea (T-126): the document tabs in the centre of the main window, tab groups in nested splitters.
#pragma once

#include "CircuitSimulator_base.h"
#include <QPointer>
#include <QWidget>
#include <map>
#include <vector>

class QMenu;
class QSplitter;
class QTabWidget;

namespace CircuitSimulator
{
	// The centre of the main window: pages (sheet views, editors) as tabs. Each tab group is a QTabWidget in document
	// mode with closable and movable tabs; the groups sit in nested QSplitters, a split puts a new group to the right of
	// (Qt::Horizontal) or below (Qt::Vertical) a group and halves its space. A group whose last tab goes is removed and
	// its splitter collapses. The area does not decide what a close or a split means: it emits closeRequested and
	// splitRequested, and the owner calls removePage or splitPage.
	// Object names: the area "centreArea"; the groups "tabGroup.<n>" (n counts up from 1) with the tab bar
	// "tabGroup.<n>.tabBar"; the tab bar's context menu (createMenu) "tabGroup.menu" with the actions
	// "tabGroup.menu.close", ".closeOthers", ".splitRight", ".splitDown" and ".moveToOther" (to the next group; disabled
	// with one group).
	class CIRCUIT_SIMULATOR_API CentreArea : public QWidget
	{
		Q_OBJECT
	public:
		explicit CentreArea(QWidget* parent = nullptr);
		~CentreArea() override;

		// Titles are plain texts: a tab shows a '&' of a block or sheet name as it is (escaped, I-026), so tabText() holds
		// "&&" for it (plainText() gives the title back).
		// Adds `page` as the last tab of `group` (null: the current group). It becomes the group's current tab only when
		// the group was empty.
		void addPage(QWidget* page, const QString& title, QTabWidget* group = nullptr);
		// Puts `page` into a new group beside `group` (null: the current group): right of it or below it.
		void splitPage(QWidget* page, const QString& title, QTabWidget* group, Qt::Orientation orientation);
		// Moves `page` to the end of `group`; the group it leaves goes when it is empty.
		void movePage(QWidget* page, QTabWidget* group);
		// Takes `page` out of its group (not deleted: it stays hidden as a child of the area); an empty group goes.
		void removePage(QWidget* page);
		// Makes `page` the current tab of its group, and its group the current group.
		void showPage(QWidget* page);
		void setTitle(QWidget* page, const QString& title);
		// A page that is not closable has no close button, and Close in its menu is disabled.
		void setClosable(QWidget* page, bool closable);
		bool isClosable(const QWidget* page) const;

		// The group that holds `page`; null when none.
		QTabWidget* groupOf(const QWidget* page) const;
		// All groups, in layout order (left to right, top to bottom).
		std::vector<QTabWidget*> groups() const;
		// The pages of `group` in tab order.
		std::vector<QWidget*> pages(const QTabWidget* group) const;
		// The group of the page shown or activated last; else the first group.
		QTabWidget* currentGroup() const;
		// The context menu of `page`'s tab (Close, Close others, Split right, Split down, Move to other group).
		QMenu* createMenu(QWidget* page, QWidget* parent);

	signals:
		// The user made `page` current (a tab click, or a tab moved into view by a close).
		void pageActivated(QWidget* page);
		// The close button or Close in the menu.
		void closeRequested(QWidget* page);
		// Split right (Qt::Horizontal) or Split down (Qt::Vertical) in the menu.
		void splitRequested(QWidget* page, Qt::Orientation orientation);

	private:
		QTabWidget* newGroup();
		// Removes the empty `group` and collapses the splitters above it.
		void dropGroup(QTabWidget* group);
		void collectGroups(QSplitter* splitter, std::vector<QTabWidget*>& found) const;
		void applyClosable(QWidget* page);

		QSplitter* m_root = nullptr;
		QPointer<QTabWidget> m_current;
		int m_nextGroup = 1;
		int m_busy = 0;	// > 0 while the area changes tabs itself: no pageActivated
		std::map<const QWidget*, bool> m_closable;
		std::map<const QWidget*, QPointer<QWidget>> m_hiddenClose;	// the close buttons taken off not closable tabs
	};
}
