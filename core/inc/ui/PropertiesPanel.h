// @file PropertiesPanel.h
// @brief Content of the Properties panel (06-ui-layout section 3, `dock.properties`): the selected element's tag or
// device binding, parameters by exposure, action bindings, terminals, linked contacts and live values; the shared
// parameters and actions of several selected parts (B4); a selected label or sheet graphic (T-114); sheet and project
// properties when nothing is selected.
#pragma once

#include "commands/ProjectSession.h"
#include "ui/ActionHub.h"
#include <QPointer>
#include <QWidget>
#include <functional>
#include <map>
#include <memory>
#include <optional>

class QFormLayout;
class QLabel;
class QScrollArea;

namespace CircuitSimulator
{
	// Shows what the session's selection names in the current block and edits it through commands, one command (one
	// undo step) per edit:
	//   tag of the device (parts that drive one)                edit.setTag
	//   "Bound to" of a follower (a part without a tag letter    edit.bindDevice
	//     whose action follows the device, e.g. an aux contact)
	//   parameter (editable; read-only ones are disabled,       edit.setParameter
	//     hidden ones are not shown)
	//   action binding (editable actions only; 02 section 4):   edit.setActionBinding
	//     a list of sources (mouse, key, device; hold or
	//     toggle), add, remove, reset to the default
	//   terminal designation override (empty = automatic)       edit.setTerminal
	//   nothing selected (T-114): the sheet's name               sheet.rename
	//     its format (paper and frame, D-045 Q3)                sheet.setFormat
	//     its function and location aspects, custom fields      sheet.setFields
	//     the project's title-block properties (H2), custom     project.setProperties
	//     fields (`fields` replaced whole)
	//   a label: its name                                       edit.renameLabel
	//     its kind and rotation (T-116)                         edit.setLabel
	//   a sheet graphic: text, text height, bold (text), line   edit.setGraphic (the whole shape)
	//     colour, fill (polyline, rectangle, circle) and line
	//     width as theme tokens
	//   device (T-116; a part bound to a device, driver or       device.setAspects
	//     follower): its function and location aspects
	//     its article: manufacturer, order number, description  device.setArticle
	//     and the contacts it offers (NO, NC, main; 0 = not
	//     stated)
	//   cross-reference text (T-116; a driver with a contact    edit.setInstanceText {key xref}
	//     mirror or a follower with a "/1.3" text): shown,
	//     offset x and y in grid units
	//   orphaned value (one part selected; a key its part no     block.removeParameterValue
	//     longer declares): listed with a Remove button
	// Number entry goes through parseQuantity with the parameter's unit (SI prefixes, decimal comma or point); a value
	// outside the declared range is refused here. A refused edit shows its reason in `properties.message` and the
	// field returns to the model's value. An edit that succeeds with an info note (edit.unusualTag of edit.setTag, T-102)
	// shows the note in `properties.note` until the next edit or selection change.
	// Device section (T-116): the device's designation as drawn (deviceDesignation on the part's sheet), its aspects
	// (empty = the sheet's, shown as the placeholder), its article and the contacts used against those offered, per
	// kind as erc.tooManyContacts counts them (a contact part with more than 2 pins: one main contact per pole, else NO
	// or NC by normallyOpen): "2 NO of 3", "1 NC" (not stated). A kind with more placed than offered is drawn in the
	// warning colour, its tooltip the erc.tooManyContacts message.
	// Groups per part (T-141), derived from the part's data, so an authored part gets them by the same rules:
	//   Tag            a part with a device that follows nothing (it has a tag letter or drives)
	//   Bound to       a follower (isFollower)
	//   Device         a part bound to a device
	//   Contacts offered / used  only when the device has contacts: one of its parts is a driver (isDriver: coil,
	//                  timer) or a follower (aux or main contact). Not for a source, lamp, motor or transformer, and
	//                  not for a pushbutton or switch (T-162, D-058: its contacts are its contact count and the linked
	//                  ones); a count stored on such a device stays in the file, unshown, and ERC ignores it.
	//   Contact mirror / Cross-reference  only where the text is drawn (a driver with contacts, a follower with a driver)
	//   Parameters     the definition's parameters that are not hidden
	//   Actions        the definition's editable actions
	//   Terminals      the pins, except those of a block port or bus fan-out (connection points, named by the port or
	//                  bus member); shown there only when a designation is set by hand, so it can be cleared
	//   Linked         a driver (its contacts), or another part with a device that something else shares
	// Formulas (T-078; number and integer parameters): an entry starting with '=' is a formula. It is syntax-checked
	// while typing (FormulaExpression::parse), the error shown under the field; a formula that does not parse is
	// refused here (no command; the reason in `properties.message`, the entry stays). With one part selected, a formula
	// shows its resolved value in grey beside the field (resolvedParameters() of the instance: along the context's
	// instance path from the project root when it leads to the current block, else the current block standalone), and a
	// value that does not resolve shows why under the field (unknown name, division by zero, ...).
	// Several selected parts: only the parameters and editable actions all of them have are shown; a value that
	// differs between them shows empty with the placeholder "mixed" (a check box partly checked). One edit sets it on
	// all of them in one command (one undo step). A selection with a wire shows only the count.
	// Action bindings: "Add" opens an unsaved key row; the binding is set when a key is entered (or the row is switched
	// to the mouse). A key that is also a command shortcut shows a warning (`.clash`; while simulating the action
	// wins), a key that other instances in the block also use shows an info (`.shared`).
	// The form is rebuilt (queued, coalesced) on selectionChanged, documentChanged and modeChanged. While simulating
	// the editors are disabled and a live section shows the part's signals and pin potentials; framePublished only
	// sets the texts of those labels.
	// Changing values while running (T-181, D8): with one part selected in a view of the simulated tree, a number
	// parameter the definition declares tunable stays editable, as a spin box (minimum, maximum, a step of about a
	// hundredth of the range, the unit as suffix) or, with suggested values, a combo box of them. A change runs
	// sim.setParameter {target "#<block instance>/.../#<instance>", key, value}: the document and the undo stack do not
	// change. It shows the value last set (by this panel, else the last applied SetParameter of the stimulus log, else
	// the compiled value). Other parameters are disabled while simulating; an editable one says why in its tooltip
	// ("not tunable"). An analog action (02 section 4a) gets a spin box in the live section,
	// `properties.analog.<key>`, that follows the frame's value and runs sim.input {kind analog, value} on a change.
	// The binding editor of an analog action offers Mouse wheel, Key pair (two key edits, `.key` raises and `.keyDown`
	// lowers the value by a step; the added row is set once both keys are entered) and Device, and no hold/toggle mode. The section starts with the live state in words, by behaviour, as the web app's
	// liveText() (I-007): a contact closed / open; a coil energised / off and the voltage across it, a timer also its
	// elapsed time, preset and output; a load on / off and its voltage; a three-phase motor running in star or delta,
	// clockwise / counter-clockwise, or stopped, and the voltage per winding; the part's active runtime warnings.
	// The raw signals follow (also for behaviours without words, e.g. a source's `tripped`).
	//
	// Object names (GUI tests, 06 section 7):
	//   properties                       this panel
	//   properties.title                 heading: part name, "Sheet", "Wire", or the selection count
	//   properties.message               reason of the last refused edit; empty otherwise
	//   properties.note                  info note of the last successful edit (edit.unusualTag); hidden otherwise
	//   properties.tag                   QLineEdit, device tag
	//   properties.boundTo               QComboBox, item data = device id (0 = unbound)
	//   properties.inputs                QSpinBox, the input count (2 to 8) of an AND, OR, NAND or NOR gate (T-234);
	//                                    runs edit.setInputs
	//   properties.signalPreview         QLabel, the signal preview of a logic block (T-235, LogicPreview.h) under the
	//                                    section "Signal preview" after the actions; in the panel's theme (its palette:
	//                                    a dark window gives the Dark diagram), rebuilt when the palette changes
	//   properties.settingRange          QComboBox, the setting range of a part with setting-range variants (motor
	//                                    protection switch, I-040), item data = maximum in A; runs edit.setSettingRange
	//   properties.parameter.<key>       QCheckBox (boolean), QComboBox (choices; editable for numbers) or QLineEdit
	//   properties.parameter.<key>.resolved  QLabel (grey), the resolved value of a formula (one part selected)
	//   properties.parameter.<key>.error QLabel, why the entry does not parse or the value does not resolve; hidden otherwise
	//   properties.orphan.<key>          QLabel, an orphaned value of the part
	//   properties.orphan.<key>.remove   QPushButton, removes it (block.removeParameterValue)
	//   properties.action.<key>          QWidget, the binding editor of an editable action
	//   properties.action.<key>.<n>.kind QComboBox of source n, item data "mouse", "key" or "device"
	//   properties.action.<key>.<n>.key  QKeySequenceEdit of a key source (one chord); analog: the key that raises it
	//   properties.action.<key>.<n>.keyDown  QKeySequenceEdit, analog action: the key that lowers the value (T-181)
	//   properties.action.<key>.<n>.mode QComboBox of a mouse or key source, item data "hold" or "toggle"
	//   properties.action.<key>.<n>.remove  QPushButton, removes source n
	//   properties.action.<key>.add      QPushButton, adds a key source
	//   properties.action.<key>.reset    QPushButton, returns to the part's default binding
	//   properties.action.<key>.mixed    QLabel, the selected parts have different bindings
	//   properties.action.<key>.clash    QLabel, warning: a key is also a command shortcut
	//   properties.action.<key>.shared   QLabel, info: other instances use the same key
	//   properties.device.designation    QLabel, the device designation as drawn, e.g. "=A1+S2-Q1"
	//   properties.device.function       QLineEdit, the device's function aspect (without '=')
	//   properties.device.location       QLineEdit, the device's location aspect (without '+')
	//   properties.device.manufacturer, properties.device.orderNumber, properties.device.description  QLineEdit
	//   properties.device.offered.<no|nc|main>  QSpinBox, the contacts the article offers (0 = not stated)
	//   properties.device.used.<no|nc|main>     QLabel, the contacts used ("2 NO of 3"); property "over" true and the
	//                                    warning colour when more are placed than offered; only kinds placed or stated
	//   properties.xref.shown            QCheckBox "Show contact mirror" (a driver: contactMirrorShown(), over its symbol's
	//                                    default) or "Show cross-reference" (a follower); edit.setInstanceText {shown} (T-220)
	//   properties.xref.x, properties.xref.y  QDoubleSpinBox, its offset in grid units
	//   properties.terminal.<pin name>   QLineEdit, the pin's designation
	//   properties.linked.<instance id>  QPushButton chip of an instance bound to the same device; a click selects it
	//   properties.live.text.state       QLabel, the state in words (simulation only; Contact, Coil, Load, Motor3)
	//   properties.live.text.voltage     QLabel, "24 V across" / "230 V per winding" (Coil, Load, Motor3)
	//   properties.live.text.timer       QLabel, elapsed / preset and the output, e.g. 1.0 / 3 s, output ON (a coil with on- or off-delay timing)
	//   properties.live.text.warning     QLabel, the active runtime warnings of the part; its row is hidden without one
	//   properties.live.<signal>         QLabel, live value of a behaviour signal (simulation only)
	//   properties.analog.<action>       QDoubleSpinBox, the value of an analog action (simulation only, T-181)
	//   properties.analogStart.<action>  QDoubleSpinBox, the start value of an analog action (edit.setAnalogValue; T-193)
	//   properties.live.pin.<pin name>   QLabel, live potential of a pin; of a logic pin its value ("1", "0", a number,
	//                                    "X", "Z"; T-201) (simulation only)
	//   properties.sheet.name            QLineEdit, name of the current sheet (read-only on a sheet of an unknown kind)
	//   properties.sheet.format          QComboBox, item data the format (none, A0-portrait .. A4-landscape)
	//   properties.sheet.frame           QLabel, the frame and title block the format draws, or "None"
	//   properties.sheet.function        QLineEdit, the sheet's function aspect (without '=')
	//   properties.sheet.location        QLineEdit, the sheet's location aspect (without '+')
	//   properties.sheet.field.<key>     QLineEdit, custom title-block field of the sheet; `.remove` QPushButton
	//   properties.sheet.field.new       QLineEdit, the name of a new sheet field (Return adds it, empty)
	//   properties.project.<key>         QLineEdit, title-block property (ProjectPropertiesDialog::titleBlockProperties:
	//                                    title, drawingNumber, documentRevision, company, customer, plant, location,
	//                                    author, checkedBy); captions as in the title block
	//   properties.project.date          QLabel, date of the last save
	//   properties.project.field.<key>   QLineEdit, custom title-block field of the project; `.remove` QPushButton
	//   properties.project.field.new     QLineEdit, the name of a new project field
	//   properties.dialog.projectProperties, properties.dialog.projectSettings  QPushButton, open the dialog (when
	//                                    the window registered it)
	//   properties.label.name            QLineEdit, the selected label's name
	//   properties.label.kind            QComboBox, item data net, pageReference or potential (disabled for an
	//                                    unsupported label)
	//   properties.label.rotation        QComboBox, item data 0, 90, 180 or 270 (where the text goes)
	//   properties.label.position        QLabel, its grid point "x, y"
	//   properties.graphic.text          QLineEdit, a text graphic's text
	//   properties.graphic.size          QDoubleSpinBox, its text height in grid units (0 = default)
	//   properties.graphic.bold          QCheckBox
	//   properties.graphic.stroke        QComboBox, item data the stroke token ("" = none)
	//   properties.graphic.fill          QComboBox, item data the fill token (polyline, rectangle, circle)
	//   properties.graphic.width         QDoubleSpinBox, line width in grid units (0 = default; not for texts)
	//   properties.graphic.image         QLabel, an image's resource id
	// Title-block fields drawn in the title block: the project properties and the sheet's aspects; custom fields are
	// stored and listed here, drawn later by the title-block designer.
	class CIRCUIT_SIMULATOR_API PropertiesPanel : public QWidget
	{
		Q_OBJECT
	public:
		explicit PropertiesPanel(ProjectSession& session, QWidget* parent = nullptr);
		~PropertiesPanel() override;

		// Builds the form now (a queued rebuild is dropped).
		void rebuild();
		// Focuses and selects the tag field, else the "Bound to" combo (double-click on a part, T-041). False when the
		// shown element has neither.
		bool focusTag();
		// Shortcut clashes are checked against the hub's actions (their current shortcuts; the form is rebuilt when a
		// shortcut setting changes, AppSettingsStore::shortcutChanged); without a hub against the registry's default shortcuts.
		void setActionHub(ActionHub* hub);
		// Width (the dock's default, T-140): the widest of the shown form and partFormWidth(), plus the margins and a
		// vertical scroll bar, so labels and fields show side by side without horizontal scrolling. In a window it is
		// at most 40 % of the window's width, but never less than the widest of those forms needs with its long rows
		// wrapped (the form wraps a row whose label and field do not fit beside each other: the field goes under the
		// label), so nothing scrolls sideways either way.
		QSize sizeHint() const override;
		// The widest size hint of the forms of the standard library's parts (the session's first library), each placed
		// alone in a scratch project and selected, in the UI language and this panel's font; 0 without a library.
		// Measured once, again after a language, font or style change.
		int partFormWidth() const;

	protected:
		void changeEvent(QEvent* event) override;

	private:
		struct Live;
		struct Preview;

		void scheduleRebuild();
		void build(QFormLayout* form);
		void buildNothingSelected(QFormLayout* form);
		// Custom title-block fields: a line per field with Remove, then a line for the name of a new one. `commit` gets
		// the records {key, text} of all fields after a change.
		void addFieldRows(QFormLayout* form, const std::map<QString, QString>& fields, const QString& prefix,
						  const std::function<void(const QVariantList&)>& commit);
		void buildLabel(QFormLayout* form, const Label& label);
		void buildGraphic(QFormLayout* form, const Graphic& graphic);
		void buildInstance(QFormLayout* form, const Definition& block, const Instance& instance);
		// The device section (T-116) of a part bound to `device`.
		void addDeviceRows(QFormLayout* form, const Definition& block, const Instance& instance, const Device& device);
		// The cross-reference text of a driver or follower (T-116): hidden and offset (Instance::texts["xref"]).
		void addCrossReferenceRows(QFormLayout* form, const Definition& block, const Instance& instance);
		// Several instances (all with a definition): their shared parameters and actions.
		void buildShared(QFormLayout* form, const Definition& block, const std::vector<const Instance*>& instances);
		// `preview`: the resolved values of the one shown instance; nullptr for several.
		void addParameterRow(QFormLayout* form, const std::vector<const Instance*>& instances, const ParameterDecl& parameter, const QString& language,
							 const Preview* preview);
		// The orphaned values of the one shown instance, each with a Remove button.
		void addOrphanRows(QFormLayout* form, const Definition& definition, const Instance& instance);
		void addActionRows(QFormLayout* form, const Definition& block, const std::vector<const Instance*>& instances, const QString& language);
		// The start value row of an analog action (T-193): "<label> at start", properties.analogStart.<key>, a spin box in
		// the action's range and step that runs edit.setAnalogValue for the instances (one undo step).
		void addAnalogStartRow(QFormLayout* form, const std::vector<const Instance*>& instances, const ActionDecl& action, const QString& label);
		QWidget* actionEditor(QWidget* parent, const Definition& block, const std::vector<Id>& instances, const QString& key, const ActionBinding& binding,
							  bool mixed, bool overridden, bool analog);
		// The editor of a tunable parameter while simulating (T-181); nullptr when `parameter` of the one shown part
		// cannot change while running here (not tunable, not a number, no live path).
		QWidget* tunableEditor(QWidget* parent, const Instance& instance, const ParameterDecl& parameter, const QString& lang);
		// The rows of the analog actions in the live section (T-181).
		void addAnalogRows(QFormLayout* form, const Definition& definition, const Instance& instance, const QString& lang);
		// The titles of the commands whose shortcut is `key`, comma-separated; empty when none.
		QString commandWithShortcut(const QKeySequence& key) const;
		void buildLive(QFormLayout* form, const Definition& block, const Instance& instance);
		void updateLive();
		// The texts in words of the live section (updateLive).
		void updateLiveTexts();
		void setFrame(const std::shared_ptr<const Frame>& frame);

		// Runs a command; on failure shows its reason and rebuilds (the fields return to the model).
		bool edit(const QString& id, const QVariantMap& arguments);
		void refuse(const QString& message);
		// The info note of a successful edit; empty hides it.
		void note(const QString& message);
		// The refusal text: MessagesPanel::messageText of the first diagnostic.
		QString messageOf(const CommandResult& result) const;
		// Parses and checks a typed number of `parameter`, then sets it; refuses a bad entry.
		void commitNumber(const std::vector<Id>& instances, const ParameterDecl& parameter, const QString& text);
		// Sets the formula entry `text` ("=..."); refuses one that does not parse (no command). False when refused.
		bool commitFormula(const std::vector<Id>& instances, const QString& key, const QString& text);
		void commitParameter(const std::vector<Id>& instances, const QString& key, const QVariant& value);
		void commitBinding(const std::vector<Id>& instances, const QString& key, const std::optional<ActionBinding>& binding);
		// The editor list: disabled while simulating.
		void addEditor(QWidget* editor);
		// Measures m_partFormWidth and m_partFormMinimum when they are not yet (partFormWidth).
		void measurePartForms() const;

		// An added source not yet set (a key row waiting for its key), for the action `key` of the shown parts.
		struct PendingSource
		{
			QString action;
			ActionSource source;
		};

		ProjectSession& m_session;
		QPointer<ActionHub> m_hub;
		std::optional<PendingSource> m_pending;
		QString m_focusAfterRebuild;	// object name of the field to focus after the next rebuild
		QLabel* m_title = nullptr;
		QLabel* m_message = nullptr;
		QLabel* m_note = nullptr;
		QScrollArea* m_scroll = nullptr;
		QPointer<QWidget> m_tagField;	// tag edit or bound-to combo of the shown element
		std::vector<QPointer<QWidget>> m_editors;
		std::unique_ptr<Live> m_live;
		std::shared_ptr<const Frame> m_frame;	// latest frame while simulating
		bool m_liveWaitsForFrame = false;	// simulating, a part shown, no frame yet
		bool m_rebuildPending = false;
		// Tunable values this panel set while simulating (T-181): "<target>.<key>" -> value; cleared when it stops.
		std::map<QString, double> m_tuned;
		mutable int m_partFormWidth = -1;	// partFormWidth(); -1 until measured
		mutable int m_partFormMinimum = 0;	// the widest minimum size hint of those forms (long rows wrapped)
	};
}
