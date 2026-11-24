// @file SymbolRulesPage.h
// @brief The symbol editor's Rules page (T-119; 02 section 7, D-045 Q6): the animation rules of the selected shape or
// group, and a preview that drives a local AnimationState from signal values set by hand, so rules can be tried
// without a simulation. Every edit is one definition.setSymbol through SymbolEditor::commit.
#pragma once

#include "model/Definition.h"
#include "render/AnimationState.h"
#include <QStringList>
#include <QWidget>
#include <functional>
#include <map>
#include <optional>
#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;
class QTimer;

namespace CircuitSimulator
{
	class SymbolEditor;

	// The edited symbol drawn with its rules evaluated on a local AnimationState (instance 1 at the root path): signal
	// values come from setSignal (a missing one reads as off / 0), time from advance(). While it is visible and a rule
	// has a transition or is a rate rule, a timer advances the time by kTick every kTick seconds. Text fields are not
	// drawn; pins are small dots in the highlight colour. Theme: the editor's.
	class CIRCUIT_SIMULATOR_API SymbolAnimationPreview : public QWidget
	{
		Q_OBJECT
	public:
		static constexpr double kTick = 0.04;	// seconds
		static constexpr int kPixels = 140;

		explicit SymbolAnimationPreview(SymbolEditor& editor, QWidget* parent = nullptr);

		// Draws `symbol` with `pins` from now on; the animation starts over when the rules changed.
		void setSymbol(const Symbol& symbol, const std::vector<PinDecl>& pins);
		const Symbol& symbol() const { return m_symbol; }
		void setSignal(const QString& signal, const SignalValue& value);
		std::optional<SignalValue> signal(const QString& signal) const;
		// Moves the local time on by `seconds` and evaluates the rules (0: evaluates at the current time).
		void advance(double seconds);
		double time() const { return m_time; }
		// Time 0, every value forgotten, the signals kept.
		void restart();
		// The value rule `rule` (depth-first numbering, AnimationState) drives now; nullptr before it was evaluated.
		const AnimatedValue* value(std::size_t rule) const;
		// The preview as drawn at `size` pixels (test hook).
		QImage image(const QSize& size) const;
		// Where the symbol point `point` lies in image(size) (test hook).
		QPointF imagePosition(const QPointF& point, const QSize& size) const;

		QSize sizeHint() const override;

	protected:
		void paintEvent(QPaintEvent* event) override;
		void showEvent(QShowEvent* event) override;
		void hideEvent(QHideEvent* event) override;

	private:
		void paint(QPainter& painter, const QSize& size) const;
		QRectF area() const;
		void updateTimer();

		SymbolEditor& m_editor;
		Symbol m_symbol;
		std::vector<PinDecl> m_pins;
		std::map<QString, SignalValue> m_signals;
		AnimationState m_state;
		double m_time = 0.0;
		bool m_moving = false;	// a rule has a transition or is a rate rule
		QTimer* m_timer = nullptr;
	};

	// The Rules page, object name "<editor>.page.rules"; the other names below start with "<editor>.rules.":
	//   shape                   which shape the rules belong to, or a hint to select one shape or group (the single
	//                           selected top-level shape; a group's rules drive the group as a whole)
	//   list                    one row per rule (describe()); the current row is the edited rule
	//   add, remove             a new state rule (target fill: "<first signal> -> lamp"), the current rule removed
	//   kind, target            the current rule's kind (state, proportional, rate) and driven property; a change of
	//                           target resets the values to the target's default (defaultValue())
	//   states                  a state rule's table: per row the cell widgets state.<row>.signal (editable combo of the
	//                           signals), state.<row>.test (is on, is off, =, >, <), state.<row>.compare (text, for =, >, <)
	//                           and state.<row>.value (a combo for visible and colours, else text: number or "x; y");
	//                           addState appends one, removeState drops the current (else the last) row
	//   signal, base, factor    a proportional or rate rule (base: proportional only)
	//   format                  a value text's format (target text, T-178; proportional only: choosing the target makes
	//                           the rule proportional with signal "value" when the behaviour has it, base 0, factor 1)
	//   duration, leave, easing the rule's transition (leave at its minimum: as entering)
	//   preview                 the SymbolAnimationPreview; signal.<name> sets a signal: a check box, or a spin box for a
	//                           signal a proportional or rate rule or a number comparison reads; restart starts over
	// A block's symbol is static in M4: the page shows a hint and takes no edits. Rules of an unknown kind are listed
	// and kept, not edited.
	class CIRCUIT_SIMULATOR_API SymbolRulesPage : public QWidget
	{
		Q_OBJECT
	public:
		explicit SymbolRulesPage(SymbolEditor& editor, QWidget* parent = nullptr);

		// The top-level shape the rules belong to: the single selected shape; nullopt otherwise.
		std::optional<std::size_t> shape() const;
		// The current rule of shape(); -1 for none.
		int currentRule() const { return m_rule; }
		void setCurrentRule(int rule);

		// Edits of shape(), one command each; false when refused, nothing changed or nothing is selected.
		bool setRules(const std::vector<SymbolRule>& rules);
		bool addRule();
		bool removeRule();
		bool addState();
		bool removeState();
		// Changes the current rule.
		bool changeRule(const std::function<void(SymbolRule&)>& change);

		SymbolAnimationPreview& preview() const { return *m_preview; }
		// The signals offered: the behaviour's (compile's behaviourSignals()), then the others the rules read.
		QStringList signalNames() const;
		// The number of rule `rule` of top-level shape `shape` in the symbol's depth-first numbering.
		static std::size_t ruleNumber(const Symbol& symbol, std::size_t shape, std::size_t rule);

		// "Fill: on → lamp", "Rotation: 0 + 90 × progress", "Rotation: +360 × speed /s".
		static QString describe(const SymbolRule& rule);
		// visible: true; opacity 1; stroke "ink"; fill "lamp"; offset (0, 0); rotation 0; scale (1, 1); dash offset 0.
		static SymbolValue defaultValue(SymbolRule::Target target);
		static QString valueText(const SymbolValue& value);
		// The value of `text` for `target`; nullopt when it does not read (a number, "x; y" for offset and scale, a
		// token or empty for colours, true/false for visible).
		static std::optional<SymbolValue> parseValue(SymbolRule::Target target, const QString& text);

		// Fills the page from the editor (on its stateChanged).
		void refresh();

	private:
		void build();
		void fillRule();
		void fillStates(const SymbolRule* rule);
		void fillSignals();
		const SymbolRule* rule() const;
		bool commitRules(const std::function<void(std::vector<SymbolRule>&)>& change);
		QComboBox* signalBox(const QString& name, const QString& current);
		QWidget* valueWidget(const QString& name, SymbolRule::Target target, const SymbolValue& value, const std::function<void(const SymbolValue&)>& commit);

		SymbolEditor& m_editor;
		QString m_name;	// "<editor>.rules"
		std::optional<std::size_t> m_shape;
		int m_rule = -1;
		bool m_loading = false;

		QLabel* m_shapeLabel = nullptr;
		QListWidget* m_list = nullptr;
		QPushButton* m_add = nullptr;
		QPushButton* m_remove = nullptr;
		QGroupBox* m_ruleBox = nullptr;
		QComboBox* m_kind = nullptr;
		QComboBox* m_target = nullptr;
		QTableWidget* m_states = nullptr;
		QPushButton* m_addState = nullptr;
		QPushButton* m_removeState = nullptr;
		QComboBox* m_signal = nullptr;
		QLineEdit* m_base = nullptr;
		QLineEdit* m_factor = nullptr;
		QLineEdit* m_format = nullptr;
		QDoubleSpinBox* m_duration = nullptr;
		QDoubleSpinBox* m_leave = nullptr;
		QComboBox* m_easing = nullptr;
		QFormLayout* m_ruleForm = nullptr;
		SymbolAnimationPreview* m_preview = nullptr;
		QGroupBox* m_previewBox = nullptr;
		QFormLayout* m_signalForm = nullptr;
		QStringList m_signalKeys;	// signals and their kind ("b:" / "n:") the form shows
	};
}
