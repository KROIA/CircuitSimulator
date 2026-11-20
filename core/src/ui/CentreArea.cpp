// @file CentreArea.cpp
// @brief CentreArea: tab groups (QTabWidget, document mode) in nested QSplitters, their tab menu and collapse.
#include "ui/CentreArea.h"
#include "ui/Translations.h"
#include <QAction>
#include <QMenu>
#include <QSplitter>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace CircuitSimulator
{
	namespace
	{
		QTabBar::ButtonPosition closeSide(const QTabBar* bar)
		{
			return QTabBar::ButtonPosition(bar->style()->styleHint(QStyle::SH_TabBar_CloseButtonPosition, nullptr, bar));
		}

		// Gives the space of `index` in `splitter` half to the widget inserted after it.
		void halve(QSplitter* splitter, int index)
		{
			QList<int> sizes = splitter->sizes();
			if (index < 0 || index + 1 >= sizes.size())
				return;
			const int total = sizes[index] + sizes[index + 1];
			sizes[index] = std::max(1, total / 2);
			sizes[index + 1] = std::max(1, total - total / 2);
			splitter->setSizes(sizes);
		}
	}

	CentreArea::CentreArea(QWidget* parent)
		: QWidget(parent)
	{
		setObjectName(QStringLiteral("centreArea"));
		QVBoxLayout* layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		m_root = new QSplitter(Qt::Horizontal, this);
		m_root->setObjectName(QStringLiteral("centreArea.splitter"));
		m_root->setChildrenCollapsible(false);
		layout->addWidget(m_root);
	}

	CentreArea::~CentreArea()
	{
		++m_busy;	// the groups go first, while the area is still whole: no signals while they do
		delete m_root;
		m_root = nullptr;
	}

	QTabWidget* CentreArea::newGroup()
	{
		QTabWidget* group = new QTabWidget;
		const int number = m_nextGroup++;
		group->setObjectName(QStringLiteral("tabGroup.%1").arg(number));
		group->tabBar()->setObjectName(QStringLiteral("tabGroup.%1.tabBar").arg(number));
		group->setDocumentMode(true);
		group->setTabsClosable(true);
		group->setMovable(true);
		group->setUsesScrollButtons(true);
		group->setElideMode(Qt::ElideRight);
		connect(group, &QTabWidget::tabCloseRequested, this, [this, group](int index) {
			if (QWidget* page = group->widget(index))
				emit closeRequested(page);
		});
		connect(group, &QTabWidget::currentChanged, this, [this, group](int index) {
			if (m_busy)
				return;
			QWidget* page = group->widget(index);
			if (!page)
				return;
			m_current = group;
			emit pageActivated(page);
		});
		QTabBar* bar = group->tabBar();
		bar->setContextMenuPolicy(Qt::CustomContextMenu);
		connect(bar, &QTabBar::customContextMenuRequested, this, [this, group, bar](const QPoint& at) {
			const int index = bar->tabAt(at);
			QWidget* page = index < 0 ? nullptr : group->widget(index);
			if (!page)
				return;
			QMenu* menu = createMenu(page, bar);
			menu->setAttribute(Qt::WA_DeleteOnClose);
			menu->popup(bar->mapToGlobal(at));
		});
		return group;
	}

	void CentreArea::addPage(QWidget* page, const QString& title, QTabWidget* group)
	{
		if (!group)
			group = currentGroup();
		if (!group)
		{
			group = newGroup();
			m_root->addWidget(group);
		}
		++m_busy;
		group->addTab(page, mnemonicSafe(title));
		--m_busy;
		if (!m_current)
			m_current = group;
		applyClosable(page);
	}

	void CentreArea::splitPage(QWidget* page, const QString& title, QTabWidget* group, Qt::Orientation orientation)
	{
		if (!group)
			group = currentGroup();
		QSplitter* parent = group ? qobject_cast<QSplitter*>(group->parentWidget()) : nullptr;
		if (!parent)
		{
			addPage(page, title, nullptr);
			return;
		}
		if (groupOf(page))
			removePage(page);
		if (!group->parentWidget())	// it was the page's own group, now gone: beside the current one instead
		{
			splitPage(page, title, nullptr, orientation);
			return;
		}
		parent = qobject_cast<QSplitter*>(group->parentWidget());
		QTabWidget* added = newGroup();
		const int index = parent->indexOf(group);
		if (parent->orientation() == orientation || parent->count() == 1)
		{
			parent->setOrientation(orientation);
			parent->insertWidget(index + 1, added);
			halve(parent, index);
		}
		else
		{
			// Across the splitter's direction: the group and the new one share a splitter of their own in its place.
			QSplitter* inner = new QSplitter(orientation);
			inner->setChildrenCollapsible(false);
			const QList<int> sizes = parent->sizes();
			parent->replaceWidget(index, inner);
			inner->addWidget(group);
			inner->addWidget(added);
			group->show();
			parent->setSizes(sizes);
			const int length = orientation == Qt::Horizontal ? group->width() : group->height();
			inner->setSizes({ std::max(1, length / 2), std::max(1, length - length / 2) });
		}
		++m_busy;
		added->addTab(page, mnemonicSafe(title));
		--m_busy;
		m_current = added;
		applyClosable(page);
	}

	void CentreArea::movePage(QWidget* page, QTabWidget* group)
	{
		QTabWidget* from = groupOf(page);
		if (!from || !group || from == group)
			return;
		const int index = from->indexOf(page);
		const QString title = from->tabText(index);
		const QString tip = from->tabToolTip(index);
		const bool closable = isClosable(page);
		removePage(page);
		++m_busy;
		const int at = group->addTab(page, title);
		group->setTabToolTip(at, tip);
		group->setCurrentIndex(at);
		--m_busy;
		m_current = group;
		setClosable(page, closable);
	}

	void CentreArea::removePage(QWidget* page)
	{
		QTabWidget* group = groupOf(page);
		if (!group)
			return;
		++m_busy;
		const int index = group->indexOf(page);
		const bool wasCurrent = group->currentIndex() == index;
		group->removeTab(index);
		page->hide();
		page->setParent(this);	// not with the group, which may go now
		--m_busy;
		m_closable.erase(page);
		const auto hidden = m_hiddenClose.find(page);
		if (hidden != m_hiddenClose.end())
		{
			if (hidden->second)
				hidden->second->deleteLater();
			m_hiddenClose.erase(hidden);
		}
		if (group->count() == 0)
			dropGroup(group);
		else if (wasCurrent && group->currentWidget())
			emit pageActivated(group->currentWidget());	// the tab that came forward
	}

	void CentreArea::dropGroup(QTabWidget* group)
	{
		QSplitter* parent = qobject_cast<QSplitter*>(group->parentWidget());
		if (m_current == group)
			m_current = nullptr;
		group->hide();
		group->setParent(nullptr);	// out of the splitter now; deleted later (the close may come from its tab bar)
		group->deleteLater();
		// Collapse: an empty splitter goes, one with a single child is replaced by it.
		while (parent && parent != m_root)
		{
			QSplitter* above = qobject_cast<QSplitter*>(parent->parentWidget());
			if (!above)
				break;
			if (parent->count() == 0)
			{
				parent->hide();
				parent->setParent(nullptr);
				parent->deleteLater();
				parent = above;
				continue;
			}
			if (parent->count() == 1)
			{
				QWidget* only = parent->widget(0);
				const QList<int> sizes = above->sizes();
				above->replaceWidget(above->indexOf(parent), only);
				only->show();
				above->setSizes(sizes);
				parent->deleteLater();
			}
			break;
		}
		if (m_root->count() == 1)
			if (QSplitter* only = qobject_cast<QSplitter*>(m_root->widget(0)))
			{
				// The root keeps the groups directly.
				m_root->setOrientation(only->orientation());
				const QList<int> sizes = only->sizes();
				while (only->count() > 0)
				{
					QWidget* child = only->widget(0);
					m_root->addWidget(child);
					child->show();
				}
				only->hide();
				only->setParent(nullptr);
				only->deleteLater();
				m_root->setSizes(sizes);
			}
	}

	void CentreArea::showPage(QWidget* page)
	{
		QTabWidget* group = groupOf(page);
		if (!group)
			return;
		++m_busy;
		group->setCurrentWidget(page);
		--m_busy;
		m_current = group;
	}

	void CentreArea::setTitle(QWidget* page, const QString& title)
	{
		if (QTabWidget* group = groupOf(page))
		{
			const int index = group->indexOf(page);
			group->setTabText(index, mnemonicSafe(title));
			group->setTabToolTip(index, title);
		}
	}

	void CentreArea::setClosable(QWidget* page, bool closable)
	{
		m_closable[page] = closable;
		applyClosable(page);
	}

	bool CentreArea::isClosable(const QWidget* page) const
	{
		const auto found = m_closable.find(page);
		return found == m_closable.end() || found->second;
	}

	void CentreArea::applyClosable(QWidget* page)
	{
		QTabWidget* group = groupOf(page);
		if (!group)
			return;
		QTabBar* bar = group->tabBar();
		const int index = group->indexOf(page);
		const QTabBar::ButtonPosition side = closeSide(bar);
		QWidget* button = bar->tabButton(index, side);
		const auto hidden = m_hiddenClose.find(page);
		if (isClosable(page))
		{
			if (!button && hidden != m_hiddenClose.end() && hidden->second && hidden->second->parentWidget() == bar)
				bar->setTabButton(index, side, hidden->second);
			if (hidden != m_hiddenClose.end())
				m_hiddenClose.erase(hidden);
		}
		else if (button)
		{
			bar->setTabButton(index, side, nullptr);	// hides it; kept for when the page is closable again
			m_hiddenClose[page] = button;
		}
	}

	QTabWidget* CentreArea::groupOf(const QWidget* page) const
	{
		for (QTabWidget* group : groups())
			if (group->indexOf(const_cast<QWidget*>(page)) >= 0)
				return group;
		return nullptr;
	}

	void CentreArea::collectGroups(QSplitter* splitter, std::vector<QTabWidget*>& found) const
	{
		for (int index = 0; index < splitter->count(); ++index)
		{
			QWidget* child = splitter->widget(index);
			if (QTabWidget* group = qobject_cast<QTabWidget*>(child))
				found.push_back(group);
			else if (QSplitter* inner = qobject_cast<QSplitter*>(child))
				collectGroups(inner, found);
		}
	}

	std::vector<QTabWidget*> CentreArea::groups() const
	{
		std::vector<QTabWidget*> found;
		collectGroups(m_root, found);
		return found;
	}

	std::vector<QWidget*> CentreArea::pages(const QTabWidget* group) const
	{
		std::vector<QWidget*> found;
		if (group)
			for (int index = 0; index < group->count(); ++index)
				found.push_back(group->widget(index));
		return found;
	}

	QTabWidget* CentreArea::currentGroup() const
	{
		if (m_current && m_current->parentWidget())
			return m_current;
		const std::vector<QTabWidget*> all = groups();
		return all.empty() ? nullptr : all.front();
	}

	QMenu* CentreArea::createMenu(QWidget* page, QWidget* parent)
	{
		QMenu* menu = new QMenu(parent);
		menu->setObjectName(QStringLiteral("tabGroup.menu"));
		QPointer<QWidget> target(page);
		const auto add = [menu](const char* name, const QString& text) {
			QAction* action = menu->addAction(text);
			action->setObjectName(QStringLiteral("tabGroup.menu.") + QString::fromLatin1(name));
			return action;
		};
		QAction* close = add("close", tr("Close"));
		close->setEnabled(isClosable(page));
		connect(close, &QAction::triggered, this, [this, target]() {
			if (target)
				emit closeRequested(target);
		});
		QAction* others = add("closeOthers", tr("Close Others"));
		QTabWidget* group = groupOf(page);
		std::vector<QPointer<QWidget>> closable;
		for (QWidget* other : pages(group))
			if (other != page && isClosable(other))
				closable.emplace_back(other);
		others->setEnabled(!closable.empty());
		connect(others, &QAction::triggered, this, [this, closable]() {
			for (const QPointer<QWidget>& other : closable)
				if (other && isClosable(other))
					emit closeRequested(other);
		});
		menu->addSeparator();
		connect(add("splitRight", tr("Split Right")), &QAction::triggered, this, [this, target]() {
			if (target)
				emit splitRequested(target, Qt::Horizontal);
		});
		connect(add("splitDown", tr("Split Down")), &QAction::triggered, this, [this, target]() {
			if (target)
				emit splitRequested(target, Qt::Vertical);
		});
		QAction* move = add("moveToOther", tr("Move to Other Group"));
		const std::vector<QTabWidget*> all = groups();
		move->setEnabled(all.size() > 1);
		connect(move, &QAction::triggered, this, [this, target]() {
			const std::vector<QTabWidget*> now = groups();
			QTabWidget* from = target ? groupOf(target) : nullptr;
			const auto at = std::find(now.begin(), now.end(), from);
			if (!from || at == now.end() || now.size() < 2)
				return;
			QTabWidget* to = std::next(at) == now.end() ? now.front() : *std::next(at);
			movePage(target, to);
			emit pageActivated(target);
		});
		return menu;
	}
}
