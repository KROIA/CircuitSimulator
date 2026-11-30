// @file SymbolEditor.h
// @brief The symbol editor (06-ui-layout section 4, 02 section 7, D-045 Q6; T-118): a centre tab where a part's symbol
// is drawn (shapes, text fields, pins, bounds) on a 0.25 grid, styled with theme tokens and previewed in the three
// themes. Every gesture is one command: definition.setSymbol with the whole symbol, or part.setPins (with the symbol
// when shapes move along).
#pragma once

#include "edit/SymbolEdits.h"
#include "model/Project.h"
#include "render/HitTest.h"
#include "render/Theme.h"
#include "ui/SheetTool.h"
#include <QImage>
#include <QPointer>
#include <QUuid>
#include <QWidget>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTabWidget;

namespace CircuitSimulator
{
	class ActionHub;
	class SheetView;
	class ShapeTool;
	class SymbolPinTool;
	class SymbolSelectTool;
	class SymbolShapeTarget;
	class SymbolTextFieldTool;

	// One element of the edited symbol: a top-level shape (a group as a whole), a text field, a pin or the contact
	// mirror placeholder (T-220).
	struct SymbolItem
	{
		enum class Kind
		{
			Shape,	// `index` into Symbol::shapes
			Text,	// `index` into Symbol::texts
			Pin,	// `index` is the pin id
			Mirror	// the contact mirror placeholder of a driver part (T-220); `index` 0
		};

		Kind kind = Kind::Shape;
		std::size_t index = 0;

		bool operator==(const SymbolItem& other) const { return kind == other.kind && index == other.index; }
		bool operator<(const SymbolItem& other) const { return kind != other.kind ? kind < other.kind : index < other.index; }
	};

	// What the editor edits: the symbol of one standard and the part's pins (a pin with id 0 is new), plus the
	// definition's resources so image shapes draw.
	struct SymbolDraft
	{
		Symbol symbol;
		std::vector<PinDecl> pins;
		std::vector<Resource> resources;
		bool mirror = false;	// T-220: the part drives a device (isDriver), so the sheet draws a contact mirror under it
	};

	// The scratch project the canvas shows a draft on: one block with one sheet holding a graphic per element, in this
	// order: the bounds (a dashed rectangle in the grid colour, no element), the shapes, the text fields (their template
	// as a text in the label colour), each pin (a small filled circle in the highlight colour and its name), and for a
	// driver part (SymbolDraft::mirror) the contact mirror placeholder (T-220): a dashed box kMirrorWidth x
	// kMirrorHeight with the sample "13-14", its top centre at contactMirrorAnchor(), in the label colour, greyed
	// (`dead`) when the mirror is hidden by default. Hit tests go through the sheet's (HitTest) and map the graphics back
	// to elements.
	class CIRCUIT_SIMULATOR_API SymbolScene
	{
	public:
		static constexpr double kPinRadius = 0.15;	// grid units
		static constexpr double kPinTextSize = 0.6;
		static constexpr double kMirrorWidth = 2.4;	// the placeholder: about one column of a mirror with one row
		static constexpr double kMirrorHeight = 1.45;

		SymbolScene();

		// Draws `draft` from now on.
		void set(const SymbolDraft& draft);
		// The block of the scene with `draft`, under the scene's block and sheet ids (a drag preview); `items` gets the
		// element of each graphic.
		Definition build(const SymbolDraft& draft, std::map<Id, SymbolItem>* items = nullptr) const;

		const Project& project() const { return m_project; }
		QUuid block() const { return m_block; }
		Id sheet() const { return m_sheet; }

		// The element of a graphic; nullopt for the bounds and unknown ids.
		std::optional<SymbolItem> itemOf(Id graphic) const;
		// The graphics of an element.
		std::vector<Id> graphicsOf(const SymbolItem& item) const;
		// The topmost element at `point` (grid) within `tolerance`; nullopt when there is none.
		std::optional<SymbolItem> itemAt(const QPointF& point, double tolerance) const;
		// The elements `rect` selects, each once, sorted: a window those whose graphics all lie inside it, a crossing
		// (T-170) also those with a graphic it touches (HitTest elementsIn).
		std::vector<SymbolItem> itemsIn(const QRectF& rect, AreaSelection mode = AreaSelection::Window) const;
		// The box of the elements' graphics as drawn (HitTest graphicBounds); null when none draws.
		QRectF boundsOf(const std::vector<SymbolItem>& items) const;

	private:
		Project m_project;
		QUuid m_block;
		Id m_sheet = 0;
		std::map<Id, SymbolItem> m_items;
	};

	// Edits the symbol of one part or block (standard IEC or ANSI, setStandard) through the action hub (refusals go to the
	// Messages panel), one undo step per gesture. Object names, <name> = "symbolTab.<definition id without braces>" (the
	// editor itself, the centre page):
	//   <name>.canvas        the drawing (a SheetView on the SymbolScene; pan, zoom and F as on a sheet; F and the start
	//                        view fit the symbol: its bounds centred, at most at the views' zoom limit, T-142). Its tool is the
	//                        editor's tool (setTool): Select, the ShapeTools (line, polyline, rectangle, circle, arc,
	//                        text) on a SymbolShapeTarget, TextField or Pin. Points snap to kSnap (Alt: free), pins to
	//                        whole grid points. The selection is outlined in every tool. The canvas keeps the keys the
	//                        window's sheet commands would take (isSheetCommandKey), so they never act on a sheet.
	//   <name>.hint          the active tool's status hint, below the canvas
	//   <name>.panel         the editor's pages (panel()). Not part of the tab (T-143): the window shows it in the
	//                        Properties dock while this editor is the active centre tab (MainWindow::setActivePage); the
	//                        editor deletes it. Its pages keep their state (current page, scroll) while other tabs show.
	//   <name>.pages         the panel's tabs; the first page "<name>.page.symbol"; SymbolEditors::open adds the
	//                        rules, parameters, actions and info pages (addSymbolPages, T-119):
	//     <name>.standard        IEC or ANSI (an ANSI symbol is authored and stored; sheets draw IEC until the project
	//                            setting picks ANSI); <name>.copyIec copies the IEC symbol into a missing ANSI one
	//     <name>.bounds.<x|y|width|height>, <name>.fitBounds   the symbol bounds; Fit = the shapes, texts and pins
	//     <name>.style.<stroke|fill|width|size|bold>, <name>.text, <name>.pin.<name|designation>   the selection
	//     <name>.mirror, <name>.mirror.shown, <name>.mirror.reset   a driver part only (T-220): the contact mirror group;
	//                            "Show contact mirror by default" (SymbolMirror::shown; off draws the placeholder greyed)
	//                            and Default Position (drops `at`). The placeholder itself is dragged on the canvas like
	//                            any element (moved()); Delete on it alone turns the default off.
	//     <name>.preview.<dark|light|print>    the symbol as the Library draws it, in each theme
	//     <name>.readOnly        shown while the part cannot be edited (a library part: copy it with part.new {from})
	//     <name>.appearance, <name>.useAppearance   a block only (T-119): whether it has its own symbol; Use Appearance
	//                            removes it (useAppearance())
	// The editor follows the session (documentChanged: undo and redo included). It edits only a part or block of the project
	// that is not read-only, in edit mode; otherwise the tools take no input and the fields are disabled. When the
	// definition is gone it emits definitionGone.
	class CIRCUIT_SIMULATOR_API SymbolEditor : public QWidget
	{
		Q_OBJECT
	public:
		static constexpr double kSnap = 0.25;	// grid units (D-045 gap default)
		static constexpr int kPreviewPixels = 72;
		// The tools; the Symbol ribbon tab has one command per tool (SymbolEditors).
		enum class Tool
		{
			Select,
			Line,
			Polyline,
			Rect,
			Circle,
			Arc,
			Text,
			TextField,
			Pin
		};

		SymbolEditor(ActionHub& hub, const QUuid& definition, QWidget* parent = nullptr);
		~SymbolEditor() override;

		QUuid definition() const { return m_definition; }
		ActionHub& hub() const { return m_hub; }
		// The part in the session's project; null when it is gone or no part.
		const Definition* part() const;
		// The edited definition: a part, or a block below the root (T-119: its own static symbol); null when it is gone.
		const Definition* target() const;
		// The edited definition is a block. Its pins are its ports: drawn, not selectable, never committed.
		bool isBlock() const;
		// A block without its own symbol in the edited standard: the draft is its appearance (blockSymbol()), and the
		// first change commits it as the block's symbol.
		bool usesAppearance() const;
		// A block: removes its symbol of the edited standard (definition.setSymbol without symbol, one undo step), so it
		// is drawn from its appearance again; false when it has none or it is not editable.
		bool useAppearance();
		// The theme tokens the style and rule fields offer (02 section 7).
		static QStringList themeTokens();
		// The target in the project, not read-only, in edit mode.
		bool editable() const;
		const QString& standard() const { return m_standard; }
		// IEC or ANSI; anything else is ignored. Drops the selection.
		void setStandard(const QString& standard);
		void setTheme(Theme::Kind theme);
		Theme::Kind theme() const { return m_theme; }

		SheetView& canvas() const;
		const SymbolScene& scene() const { return m_scene; }
		// The symbol of the standard and the pins as committed (a missing standard: an empty symbol).
		const SymbolDraft& draft() const { return m_draft; }
		// The definition has a symbol in the edited standard.
		bool hasSymbol() const;

		void setTool(Tool tool);
		Tool tool() const { return m_tool; }
		// Test hook: the pin tool (its pending points).
		const SymbolPinTool& pinTool() const { return *m_pinTool; }

		const std::vector<SymbolItem>& selection() const { return m_selection; }
		// Keeps only elements that exist; refreshes the canvas and the panel.
		void setSelection(std::vector<SymbolItem> items);
		// The selected shapes and text fields can be scaled (no pin is selected, something is).
		bool selectionResizable() const;

		// Edits, one command each; false when refused (reported) or nothing changed.
		// Commits `draft`: part.setPins {pins, symbol?} when the pins changed, else definition.setSymbol.
		bool commit(const SymbolDraft& draft);
		bool addShape(const SymbolShape& shape);
		bool addTextField(const QPointF& position, const QString& text);
		// New pins at `points` (whole grid points), named by part.setPins.
		bool addPins(const std::vector<QPoint>& points);
		bool deleteSelection();
		bool reorderSelection(ShapeOrder order);
		bool groupSelection();
		bool ungroupSelection();
		// The contact mirror placeholder (T-220, a driver part): shown by default or not, and back to the default place
		// (centred below the drawing). One definition.setSymbol each; false when nothing changes or no mirror is drawn.
		bool setMirrorShown(bool shown);
		bool resetMirrorPosition();
		// Bounds = the box of the shapes, text fields and pins, outward to kSnap.
		bool fitBounds();
		// Copies the IEC symbol into the edited standard (ANSI without a symbol).
		bool copyIec();
		// Sets the text of a text shape or the template of a text field; false when `item` has none or it is refused.
		bool setItemText(const SymbolItem& item, const QString& text);
		// The draft with the selection moved by `delta` (pins by whole grid steps) or scaled about `origin`.
		SymbolDraft moved(const QPointF& delta) const;
		SymbolDraft scaled(const QPointF& origin, double sx, double sy) const;
		// The draft with `change` applied to every selected shape (a group's shapes instead of the group).
		SymbolDraft styled(const std::function<void(SymbolShape&)>& change) const;
		// The text of an element as the in-place editor shows it; nullopt for one without text.
		std::optional<QString> itemText(const SymbolItem& item) const;
		// Where the in-place editor of an element's text sits (grid).
		QPointF itemTextPosition(const SymbolItem& item) const;

		// How many pins one gesture of the pin tool adds: the fewest that make the count fit the behaviour's pin rule
		// (a contact's pins come in pairs), 1 when no count up to 6 more fits or there is no rule.
		int pinsPerGesture() const;
		// The text field templates offered while typing one: {tag} and {<parameter key>} of the part's parameters.
		QStringList textCompletions() const;

		// A drag's preview: the canvas draws `draft` instead until it is cleared (nullopt).
		void setPreview(const std::optional<SymbolDraft>& draft);
		// The preview's block (SheetTool::previewBlock); null without a preview.
		const Definition* previewBlock() const { return m_preview ? &*m_preview : nullptr; }

		// Adds a page to the panel after the pages there (T-119: rules, parameters, actions, info).
		void addPage(QWidget* page, const QString& title);
		// The panel holding the pages ("<name>.panel", T-143); null once deleted with the window's Properties dock.
		QWidget* panel() const { return m_panel; }
		// The preview of the committed symbol in `theme` (the <name>.preview.* images).
		QImage previewImage(Theme::Kind theme) const;
		// Reads the definition again (normally on documentChanged).
		void refresh();

		// Unsaved changes (T-144). The baseline is the edited definition as it was when the editor opened or when the
		// project was last saved (markSaved), whichever came later. The editor is modified while the editor's content of
		// the definition (sameEditedContent) differs from the baseline, or while it edits a part made for it (New Part,
		// Edit Copy: setCreated) that was not saved since. A read-only or gone definition is never modified.
		bool isModified() const;
		bool isCreated() const { return m_created; }
		void setCreated(bool created) { m_created = created; }
		// The baseline (see above); null when the definition was gone when the editor opened.
		const Definition* baseline() const { return m_baseline ? &*m_baseline : nullptr; }
		// The project was saved (or is clean again): the definition as it is now becomes the baseline, and a created part
		// counts as saved.
		void markSaved();
		// What the editor changes of a definition: names, description, category, tag letter, drives and symbols; of a
		// part also its pins, parameters, actions and resources. A block's sheets, ports, appearance and parameters are
		// edited elsewhere and are left out.
		static bool sameEditedContent(const Definition& a, const Definition& b);
		// Puts the editor's content of `baseline` (sameEditedContent) back into `definition` (the same id). A part keeps
		// its revision, change notes and pin counter (numbers are never reused); a block keeps every resource it has.
		static void restoreEditedContent(Definition& definition, const Definition& baseline);

	signals:
		void definitionGone();
		// The tool, the selection or the editable state changed (the Symbol ribbon tab follows).
		void stateChanged();

	private:
		bool run(const QString& command, const QVariantMap& arguments);
		void buildPanel();
		void updatePanel();
		void updatePreviews();
		void updateCanvas();
		// Commits a style change of the selected shapes.
		void commitStyle(const std::function<void(SymbolShape&)>& change);
		void commitSize(double size);
		void commitBounds();
		void commitPin();

		ActionHub& m_hub;
		QUuid m_definition;
		QString m_standard = QStringLiteral("IEC");
		Theme::Kind m_theme = Theme::Kind::Dark;
		SymbolScene m_scene;
		SymbolDraft m_draft;
		std::optional<Definition> m_preview;
		std::vector<SymbolItem> m_selection;
		Tool m_tool = Tool::Select;
		bool m_gone = false;
		std::optional<Definition> m_baseline;	// T-144
		bool m_created = false;					// T-144: a part made for this editor, not saved since
		bool m_updating = false;	// the panel is being filled: its signals commit nothing
		std::map<Theme::Kind, QImage> m_previewImages;

		SheetView* m_canvas = nullptr;
		std::unique_ptr<SymbolShapeTarget> m_target;
		std::unique_ptr<SymbolSelectTool> m_selectTool;
		std::vector<std::unique_ptr<ShapeTool>> m_shapeTools;
		std::unique_ptr<SymbolTextFieldTool> m_textFieldTool;
		std::unique_ptr<SymbolPinTool> m_pinTool;

		QPointer<QWidget> m_panel;	// T-143: shown in the Properties dock
		QTabWidget* m_pages = nullptr;
		QComboBox* m_standardBox = nullptr;
		QPushButton* m_copyIec = nullptr;
		QDoubleSpinBox* m_bounds[4] = {};
		QPushButton* m_fitBounds = nullptr;
		QGroupBox* m_selectionBox = nullptr;
		QComboBox* m_stroke = nullptr;
		QComboBox* m_fill = nullptr;
		QDoubleSpinBox* m_width = nullptr;
		QDoubleSpinBox* m_size = nullptr;
		QCheckBox* m_bold = nullptr;
		QLineEdit* m_text = nullptr;
		QLineEdit* m_pinName = nullptr;
		QLineEdit* m_pinDesignation = nullptr;
		QComboBox* m_pinSignalType = nullptr;	// T-196: bit, int or real; enabled for a logic pin of a part
		std::map<Theme::Kind, QLabel*> m_previews;
		QGroupBox* m_mirrorBox = nullptr;	// T-220
		QCheckBox* m_mirrorShown = nullptr;
		QPushButton* m_mirrorReset = nullptr;
		QLabel* m_readOnly = nullptr;
		QLabel* m_appearance = nullptr;
		QPushButton* m_useAppearance = nullptr;
		QLabel* m_hint = nullptr;
	};
}
