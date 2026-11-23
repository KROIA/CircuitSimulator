// @file TST_symbolEditorClose.h
// @brief Unsaved changes of the symbol editor (T-144): closing an unmodified tab asks nothing; a modified tab ("*" in
// its title) asks Save / Discard / Cancel ("symbolEditor.savePrompt"): Cancel keeps it, Discard puts the part back (one
// undo step) or removes a new part, Save keeps the change; closing the window asks the same before the project's save
// prompt. MainWindow with a new project, unthreaded; the prompts are answered by a PromptAnswer that lives only as long
// as the step that may open them, so no box stays open and no answer is left for a later test.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "TST_fileWorkflow.h"
#include <QAbstractButton>
#include <QApplication>
#include <QMessageBox>
#include <QPointer>
#include <QTabWidget>
#include <QTimer>
#include <map>

namespace SymbolEditorCloseTestHelpers
{
	using namespace CircuitSimulator;

	// While it lives, answers each visible message box named after a key of `answers` with that button and counts it.
	class PromptAnswer
	{
	public:
		explicit PromptAnswer(std::map<QString, QMessageBox::StandardButton> answers)
			: m_answers(std::move(answers))
		{
			m_timer.setInterval(10);
			QObject::connect(&m_timer, &QTimer::timeout, [this]() { answerVisible(); });
			m_timer.start();
		}
		PromptAnswer(const PromptAnswer&) = delete;
		PromptAnswer& operator=(const PromptAnswer&) = delete;

		int count(const QString& name) const
		{
			const auto found = m_counts.find(name);
			return found != m_counts.end() ? found->second : 0;
		}
		const QStringList& texts() const { return m_texts; }

	private:
		void answerVisible()
		{
			for (QWidget* window : QApplication::topLevelWidgets())
			{
				QMessageBox* box = qobject_cast<QMessageBox*>(window);
				if (!box || !box->isVisible())
					continue;
				const auto answer = m_answers.find(box->objectName());
				if (answer == m_answers.end())
					continue;
				++m_counts[box->objectName()];
				m_texts.append(box->text());
				if (QAbstractButton* button = box->button(answer->second))
					button->click();
				else
					box->reject();
				return;
			}
		}

		std::map<QString, QMessageBox::StandardButton> m_answers;
		std::map<QString, int> m_counts;
		QStringList m_texts;
		QTimer m_timer;
	};

	const QString kPrompt = QStringLiteral("symbolEditor.savePrompt");
	const QString kProjectPrompt = QStringLiteral("fileWorkflow.savePrompt");

	inline bool newProject(MainWindow& window)
	{
		window.session().setThreaded(false);
		return window.actionHub().run(QStringLiteral("file.new")).ok;
	}

	// A new contact part opened in the symbol editor (as Edit Symbol does; `created`: as New Part does).
	inline SymbolEditor* openNewPart(MainWindow& window, const QString& name, bool created = false)
	{
		const CommandResult made = window.actionHub().run(QStringLiteral("part.new"), { { "name", name }, { "behaviour", QStringLiteral("Contact") } });
		if (!made.ok)
			return nullptr;
		const QUuid part = QUuid::fromString(made.data.toString());
		if (!window.actionHub().run(QStringLiteral("view.symbolEditor"), { { "definition", made.data.toString() }, { "created", created } }).ok)
			return nullptr;
		return window.symbolEditors().editor(part);
	}

	// Adds a circle to the edited symbol (one undo step).
	inline bool change(SymbolEditor& editor)
	{
		SymbolShape circle;
		circle.type = SymbolShape::Type::Circle;
		circle.position = QPointF(2, 2);
		circle.radius = 1;
		return editor.addShape(circle);
	}

	inline QString tabTitle(MainWindow& window, QWidget* page)
	{
		QTabWidget* group = window.centreArea().groupOf(page);
		return group ? group->tabText(group->indexOf(page)) : QString();
	}

	// Asks to close the tab of `page` as its close button does.
	inline void requestClose(MainWindow& window, QWidget* page)
	{
		if (QTabWidget* group = window.centreArea().groupOf(page))
			emit group->tabCloseRequested(group->indexOf(page));
		QApplication::processEvents();
	}

	inline const Symbol* storedSymbol(MainWindow& window, const QUuid& part)
	{
		const Definition* definition = window.session().context().project.definition(part);
		if (!definition)
			return nullptr;
		const auto found = definition->symbols.find(QStringLiteral("IEC"));
		return found != definition->symbols.end() ? &found->second : nullptr;
	}
}

class TST_symbolEditorClose : public UnitTest::Test
{
	TEST_CLASS(TST_symbolEditorClose)
public:
	TST_symbolEditorClose()
		: Test("TST_symbolEditorClose")
	{
		ADD_TEST(TST_symbolEditorClose::unmodifiedClosesSilently);
		ADD_TEST(TST_symbolEditorClose::modifiedAsksCancelDiscardSave);
		ADD_TEST(TST_symbolEditorClose::newPartDiscardRemovesIt);
		ADD_TEST(TST_symbolEditorClose::windowCloseAsks);
	}

private:
	// An editor without changes closes without a prompt; its title has no "*".
	TEST_FUNCTION(unmodifiedClosesSilently)
	{
		TEST_START;
		using namespace SymbolEditorCloseTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));
		SymbolEditor* editor = openNewPart(window, QStringLiteral("Quiet contact"));
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		const QUuid part = editor->definition();
		TEST_ASSERT(!editor->isModified());
		TEST_ASSERT(!tabTitle(window, editor).contains('*'));
		const int steps = window.session().undoStack().count();

		PromptAnswer answer({ { kPrompt, QMessageBox::Cancel } });
		requestClose(window, editor);
		TEST_COMPARE(answer.count(kPrompt), 0);
		TEST_ASSERT(window.symbolEditors().editor(part) == nullptr);
		TEST_ASSERT(window.session().context().project.definition(part) != nullptr);
		TEST_COMPARE(window.session().undoStack().count(), steps);
	}

	// A change marks the tab with "*". Cancel keeps the tab and the change; Discard closes it and puts the symbol back
	// (one undo step, which undo takes back); a second change answered with Save closes the tab and keeps it.
	TEST_FUNCTION(modifiedAsksCancelDiscardSave)
	{
		TEST_START;
		using namespace SymbolEditorCloseTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));
		SymbolEditor* editor = openNewPart(window, QStringLiteral("Edited contact"));
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		const QUuid part = editor->definition();
		const Symbol* stored = storedSymbol(window, part);
		const Symbol before = stored ? *stored : Symbol();
		TEST_ASSERT(change(*editor));
		TEST_ASSERT(editor->isModified());
		TEST_ASSERT_M(tabTitle(window, editor).endsWith('*'), "the title marks the change: " + tabTitle(window, editor).toStdString());

		{
			PromptAnswer answer({ { kPrompt, QMessageBox::Cancel } });
			requestClose(window, editor);
			TEST_COMPARE(answer.count(kPrompt), 1);
		}
		TEST_ASSERT(window.symbolEditors().editor(part) == editor);
		TEST_ASSERT(editor->isModified());
		stored = storedSymbol(window, part);
		TEST_ASSERT(stored && stored->shapes.size() == before.shapes.size() + 1);

		const int steps = window.session().undoStack().count();
		{
			PromptAnswer answer({ { kPrompt, QMessageBox::Discard } });
			requestClose(window, editor);
			TEST_COMPARE(answer.count(kPrompt), 1);
		}
		QApplication::processEvents();
		TEST_ASSERT(window.symbolEditors().editor(part) == nullptr);
		stored = storedSymbol(window, part);
		TEST_ASSERT_M(stored ? *stored == before : before.shapes.empty(), "the symbol is back as it was");
		TEST_COMPARE(window.session().undoStack().count(), steps + 1);	// symbol.discard
		TEST_ASSERT(window.session().run(QStringLiteral("edit.undo")).ok);
		stored = storedSymbol(window, part);
		TEST_ASSERT(stored && stored->shapes.size() == before.shapes.size() + 1);

		// Save keeps the change (already in the project) and closes the tab.
		TEST_ASSERT(window.actionHub().run(QStringLiteral("view.symbolEditor"), { { "definition", part.toString(QUuid::WithoutBraces) } }).ok);
		editor = window.symbolEditors().editor(part);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		TEST_ASSERT(!editor->isModified());	// the baseline is the part as the editor found it
		TEST_ASSERT(change(*editor));
		const int saved = window.session().undoStack().count();
		{
			PromptAnswer answer({ { kPrompt, QMessageBox::Save } });
			requestClose(window, editor);
			TEST_COMPARE(answer.count(kPrompt), 1);
		}
		QApplication::processEvents();
		TEST_ASSERT(window.symbolEditors().editor(part) == nullptr);
		stored = storedSymbol(window, part);
		TEST_ASSERT(stored && stored->shapes.size() == before.shapes.size() + 2);
		TEST_COMPARE(window.session().undoStack().count(), saved);
	}

	// A part made for the editor (New Part, Edit Copy) counts as a change: Discard removes it again; Cancel keeps it.
	TEST_FUNCTION(newPartDiscardRemovesIt)
	{
		TEST_START;
		using namespace SymbolEditorCloseTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));
		SymbolEditor* editor = openNewPart(window, QStringLiteral("New contact"), true);
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		const QUuid part = editor->definition();
		TEST_ASSERT(editor->isCreated() && editor->isModified());
		TEST_ASSERT(tabTitle(window, editor).endsWith('*'));
		{
			PromptAnswer answer({ { kPrompt, QMessageBox::Cancel } });
			requestClose(window, editor);
			TEST_COMPARE(answer.count(kPrompt), 1);
			TEST_ASSERT(!answer.texts().isEmpty() && answer.texts().front().contains(QStringLiteral("New contact")));
		}
		TEST_ASSERT(window.symbolEditors().editor(part) == editor);
		{
			PromptAnswer answer({ { kPrompt, QMessageBox::Discard } });
			requestClose(window, editor);
			TEST_COMPARE(answer.count(kPrompt), 1);
		}
		QApplication::processEvents();
		TEST_ASSERT(window.symbolEditors().editor(part) == nullptr);
		TEST_ASSERT(window.session().context().project.definition(part) == nullptr);
	}

	// Closing the window with a modified editor asks for the editor first: Cancel keeps the window; Save keeps the change
	// and the project's prompt follows (Cancel there keeps the window too); Discard puts the part back, then Discard at
	// the project's prompt closes the window.
	TEST_FUNCTION(windowCloseAsks)
	{
		TEST_START;
		using namespace SymbolEditorCloseTestHelpers;
		ForeignInputGuardTestHelpers::ForeignInputGuard guard;
		FileWorkflowTestHelpers::SettingsFolder settings;	// the window writes its layout when it closes

		MainWindow window;
		TEST_ASSERT(ForeignInputGuardTestHelpers::showExposed(window));
		TEST_ASSERT(newProject(window));
		SymbolEditor* editor = openNewPart(window, QStringLiteral("Window contact"));
		TEST_ASSERT(editor != nullptr);
		if (!editor)
			return;
		const QUuid part = editor->definition();
		const Symbol* stored = storedSymbol(window, part);
		const Symbol before = stored ? *stored : Symbol();
		TEST_ASSERT(change(*editor));

		{
			PromptAnswer answer({ { kPrompt, QMessageBox::Cancel }, { kProjectPrompt, QMessageBox::Cancel } });
			TEST_ASSERT(!window.close());
			TEST_COMPARE(answer.count(kPrompt), 1);
			TEST_COMPARE(answer.count(kProjectPrompt), 0);
		}
		TEST_ASSERT(window.isVisible());
		TEST_ASSERT(window.symbolEditors().editor(part) == editor && editor->isModified());

		{
			PromptAnswer answer({ { kPrompt, QMessageBox::Save }, { kProjectPrompt, QMessageBox::Cancel } });
			TEST_ASSERT(!window.close());
			TEST_COMPARE(answer.count(kPrompt), 1);
			TEST_COMPARE(answer.count(kProjectPrompt), 1);
		}
		TEST_ASSERT(window.isVisible());
		stored = storedSymbol(window, part);
		TEST_ASSERT(stored && stored->shapes.size() == before.shapes.size() + 1);

		{
			PromptAnswer answer({ { kPrompt, QMessageBox::Discard }, { kProjectPrompt, QMessageBox::Discard } });
			TEST_ASSERT(window.close());
			TEST_COMPARE(answer.count(kPrompt), 1);
			TEST_COMPARE(answer.count(kProjectPrompt), 1);
		}
		TEST_ASSERT(!window.isVisible());
		stored = storedSymbol(window, part);
		TEST_ASSERT_M(stored ? *stored == before : before.shapes.empty(), "Discard put the symbol back before the window closed");
	}
};

TEST_INSTANTIATE(TST_symbolEditorClose);
