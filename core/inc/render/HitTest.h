// @file HitTest.h
// @brief Hit testing beside the renderer (05-editor-architecture section 7): element at a point, elements in a
// rectangle, nearest pin, nearest wire point. Tools, tests and automation use the same functions.
// All coordinates are in grid units on the sheet.
#pragma once

#include "model/Project.h"
#include <QPointF>
#include <QLineF>
#include <QRectF>
#include <optional>
#include <utility>
#include <vector>

namespace CircuitSimulator
{
	struct PinHit
	{
		PinRef pin;
		QPoint position;	// grid point of the pin on the sheet
	};

	struct WirePointHit
	{
		Id wire = 0;
		QPoint position;	// grid point on the wire; a segment end when the segment is not axis-parallel
	};

	struct WireVertexHit
	{
		Id wire = 0;
		int index = 0;		// into the wire's points: 0 and the last are its ends, the others its corners
		QPoint position;	// grid point of the vertex
	};

	// The stand-in box of an instance on the sheet, from its pin extents and the symbol origin (renderer v0).
	// Instances without pins (missing definitions) get a box of 1.6 grid around their origin. A block gets the body
	// of its appearance instead: (0, 0) to blockSize() from its origin, rotated and mirrored with the instance (T-067).
	CIRCUIT_SIMULATOR_API QRectF standInBox(const Project& project, const Instance& instance);

	// The box around the content of a sheet: the stand-in boxes of its instances and their texts as drawn
	// (instanceLabels() in the project's symbol standard: a port's name beside its symbol, I-030), the points of its
	// wires, and the boxes of its labels and graphics (T-109); with `elements` not empty only those of them. Null when
	// there is nothing (sheet view fit, copy as image, CLI bench).
	CIRCUIT_SIMULATOR_API QRectF contentBounds(const Project& project, const Definition& block, Id sheet, const std::vector<Id>& elements = {});

	// The box of a label as drawn (T-109): its point, its line, flag or bar, and its text (measured in the schematic
	// font even where the view hides texts).
	CIRCUIT_SIMULATOR_API QRectF labelBounds(const Label& label);
	// The box of a sheet graphic (T-109): the outline of a line, polyline, rect, circle or arc grown by half its line
	// width, a text's box, an image's corners, a group's shapes together. Null for an unknown shape.
	CIRCUIT_SIMULATOR_API QRectF graphicBounds(const Graphic& graphic);

	// The box of an instance on the sheet: the `bounds` of its symbol in `standard` (else IEC), rotated and mirrored
	// with the instance; a fan-out part without one: the bounds of its generated symbol (T-081); else the stand-in box
	// (for a block: its appearance body).
	CIRCUIT_SIMULATOR_API QRectF instanceBounds(const Project& project, const Instance& instance,
												const QString& standard = QStringLiteral("IEC"));
	// The box a placed part may draw in while it animates (I-042): instanceBounds() united with the area every group
	// that a rotation rule turns sweeps around its pivot over the angles the rule can give (the drawn angle, a state's
	// angle, base + factor * signal over the range of the action it reads; a full turn for a rate rule or another
	// signal). Equal to instanceBounds() for a part whose turning groups stay inside it (every library part but the
	// rheostat and the spinning arcs of Motor 1~, Motor DC and Motor 3~ (U V W)). Point hits (elementAt), crossing
	// selection and the renderer's culling use it.
	CIRCUIT_SIMULATOR_API QRectF instanceReach(const Project& project, const Instance& instance,
											   const QString& standard = QStringLiteral("IEC"));

	// The box of what `symbol` draws (T-134), in symbol coordinates: the outlines of its shapes grown by half their line
	// width, text shapes by their box, groups by their shapes, all as drawn without animation. Null without shapes. A live
	// value text (a text shape with a text rule) is left out: it is a data line under the tag (I-044).
	// Unlike `bounds` (hit testing), it is the drawing's own extent: tags and cross-reference texts keep their gap to it.
	CIRCUIT_SIMULATOR_API QRectF symbolDrawingBounds(const Symbol& symbol);
	// Where a driver's contact mirror goes in symbol coordinates (T-220): the top centre of its table. The symbol's
	// `mirror.at` when set, else centred 0.4 below what the symbol draws (symbolDrawingBounds(), its `bounds` when it
	// draws nothing) — the place the sheet uses for a part that is not turned.
	CIRCUIT_SIMULATOR_API QPointF contactMirrorAnchor(const Symbol& symbol);
	// Whether the contact mirror of `instance` (a driver) is drawn (T-220): its instance text "xref" hidden: no; shown
	// (InstanceText::shown): yes; else the default of its symbol in `standard` (SymbolMirror::shown, true without one).
	CIRCUIT_SIMULATOR_API bool contactMirrorShown(const Project& project, const Instance& instance,
												  const QString& standard = QStringLiteral("IEC"));
	// The same for an instance on the sheet (turned and mirrored with it); instanceBounds() for a part without a symbol
	// in `standard` (and IEC) or one that draws nothing, and for a block (its body).
	CIRCUIT_SIMULATOR_API QRectF drawingBounds(const Project& project, const Instance& instance,
											   const QString& standard = QStringLiteral("IEC"));
	// The texts of the symbol a block without one of its own is drawn with (its appearance, T-067): the port names and
	// the title in `language`, each with its box in symbol coordinates (origin = the body's top-left corner; I-030).
	// Empty for a part.
	CIRCUIT_SIMULATOR_API std::vector<std::pair<QString, QRectF>> blockSymbolTexts(const Project& project, const Definition& block,
																				  const QString& language = QStringLiteral("en"));

	// A movable text of a placed part (T-134, T-133, D-055) as drawn on the sheet. Each has a key in Instance::texts:
	// a symbol text field its own key ("tag", "volt", ...), the tag of a symbol without a "{tag}" field "tag", a driver's
	// contact mirror or a follower's "/1.3" text "xref". Its offset (InstanceText::offset) is in the part's own frame
	// (grid units, before the part's mirror and rotation): it turns and mirrors with the part, the text stays upright.
	struct InstanceLabel
	{
		enum class Kind
		{
			Field,			// a symbol text field without "{tag}" (a voltage, a delay, a port's name)
			Tag,			// the device designation: a "{tag}" field, or the tag of a symbol without one
			ContactMirror,	// a driver's contact mirror (the whole table)
			CrossReference	// a follower's "/1.3"
		};

		Kind kind = Kind::Field;
		Id instance = 0;
		QString key;		// in Instance::texts
		QRectF box;			// on the sheet, as drawn (uprightTextBox(); the mirror's table)
		QPointF offset;		// the instance's offset for `key` (part frame); null at the default place
	};

	// The movable texts of the instances of `sheet` (only of `instance` when not 0) in drawing order: per instance its
	// fields and tag, then the cross-reference texts. Hidden texts, empty texts and stand-in boxes (no symbol) are left
	// out. Texts are filled without a frame (edit mode). Empty below the text zoom is the caller's business.
	CIRCUIT_SIMULATOR_API std::vector<InstanceLabel> instanceLabels(const Project& project, const Definition& block, Id sheet,
																	const QString& standard = QStringLiteral("IEC"), Id instance = 0);
	// The movable text at `point`, the last drawn first; nullopt when there is none. A field or tag whose box centre lies
	// inside its own part's drawing (drawingBounds(); the coil's voltage in its rectangle) is not taken, so a press there
	// still takes the part.
	CIRCUIT_SIMULATOR_API std::optional<InstanceLabel> instanceLabelAt(const Project& project, const Definition& block, Id sheet,
																	   const QPointF& point, const QString& standard = QStringLiteral("IEC"));
	// A label offset (part frame) as a vector on the sheet, and a vector on the sheet (a drag) in the part frame.
	CIRCUIT_SIMULATOR_API QPointF labelOffsetToSheet(const Instance& instance, const QPointF& offset);
	CIRCUIT_SIMULATOR_API QPointF labelOffsetFromSheet(const Instance& instance, const QPointF& sheetVector);

	// The link the sheet draws from a selected part to one of its texts (T-133): a backdrop in `hl` around `box` and a
	// dashed `hl` line from the part's origin to the nearest point of the box.
	struct LabelLink
	{
		Id instance = 0;
		QString key;
		QRectF box;
		QLineF line;
	};
	// The links drawn for `selection` on `sheet`: only when it is one instance of the sheet; its contact mirror or
	// "/1.3" text always, its other texts when moved (offset not null). Empty otherwise.
	CIRCUIT_SIMULATOR_API std::vector<LabelLink> labelLinks(const Project& project, const Definition& block, Id sheet,
															const std::vector<Id>& selection, const QString& standard = QStringLiteral("IEC"));

	// A cross-reference text hit (T-111) and the place it refers to.
	struct CrossReferenceHit
	{
		enum class Kind
		{
			Contact,		// a row of a driver's contact mirror: `target` is the contact (follower) instance
			Driver,			// "/1.3" beside a follower: `target` is the driver instance
			PageReference	// "/2.1" beside a page reference: `target` is the partner label
		};

		Kind kind = Kind::Contact;
		Id source = 0;		// the driver, follower or page reference the text is drawn for
		Id target = 0;
		Id sheet = 0;		// the target's sheet in the block
		QPointF point;		// the target's reference point (CrossReferencePlace::point)
		QString location;	// "1.5" (referenceText())
		QString text;		// the text as drawn, e.g. "1.5 13-14", "/1.3"
	};

	// The cross-reference text drawn at `point` on `sheet` (SheetRenderer, in `standard`): a contact mirror row, a
	// follower's driver place or a page-reference partner; the text drawn last wins. nullopt when none is there (also a
	// mirror's lines and glyphs, which refer to no single contact).
	CIRCUIT_SIMULATOR_API std::optional<CrossReferenceHit> crossReferenceAt(const Project& project, const Definition& block, Id sheet,
																			const QPointF& point,
																			const QString& standard = QStringLiteral("IEC"));

	// The topmost element at `point`, in the order the layers are drawn, the last drawn first: a label whose box
	// (labelBounds) contains it (T-109), an instance whose box (instanceReach, I-042) contains it, a wire passing within
	// `tolerance`, else a graphic (T-109): an image or text inside its box, a filled rect, circle or closed polyline
	// inside, any line within `tolerance` of its stroke (an unfilled rect is hit on its edge only, so a drawn frame
	// does not cover the sheet). 0 when there is none.
	CIRCUIT_SIMULATOR_API Id elementAt(const Project& project, const Definition& block, Id sheet, const QPointF& point,
									   double tolerance = 0.3, const QString& standard = QStringLiteral("IEC"));

	// How an area selects (T-170, as KiCad): a window takes what lies wholly inside it, a crossing also what it touches.
	enum class AreaSelection
	{
		Window,
		Crossing
	};

	// The kind of an area dragged from `from` to `to` (T-170, KiCad's rule): left to right (or straight up or down) a
	// window, right to left a crossing. The vertical direction does not matter.
	CIRCUIT_SIMULATOR_API AreaSelection areaSelectionOf(const QPointF& from, const QPointF& to);

	// Whether the segment from `a` to `b` touches the closed rectangle `rect`: an end inside, or the segment crossing it
	// (a true segment test, not the segment's box; T-170).
	CIRCUIT_SIMULATOR_API bool segmentTouchesRect(const QPointF& a, const QPointF& b, const QRectF& rect);

	// The elements `rect` selects; instances first, then wires, labels and graphics, each in sheet order.
	// Window: instances whose box (instanceBounds) and pins, wires whose points, labels and graphics whose boxes lie wholly
	// inside; a part's movable texts (instanceLabels) do not count.
	// Crossing (T-170): in addition everything `rect` touches: an instance whose reach (instanceReach), a pin or one of its movable texts
	// (tag, fields, contact mirror, "/1.3") it touches; a wire with a segment that touches it (segmentTouchesRect); a
	// label whose box or page-reference text ("/2.1") it touches; a graphic whose stroke it touches (a filled shape also
	// inside; a text or an image its box). The rectangle is closed: touching an edge counts.
	CIRCUIT_SIMULATOR_API std::vector<Id> elementsIn(const Project& project, const Definition& block, Id sheet, const QRectF& rect,
													 AreaSelection mode = AreaSelection::Window,
													 const QString& standard = QStringLiteral("IEC"));

	// The pin nearest to `point` within `maxDistance`; nullopt when there is none.
	CIRCUIT_SIMULATOR_API std::optional<PinHit> nearestPin(const Project& project, const Definition& block, Id sheet,
														   const QPointF& point, double maxDistance = 1.0);

	// The grid point on a wire nearest to `point` within `maxDistance`; nullopt when there is none.
	CIRCUIT_SIMULATOR_API std::optional<WirePointHit> nearestWirePoint(const Definition& block, Id sheet, const QPointF& point,
																	   double maxDistance = 1.0);

	// The wire vertex (a corner or an end, T-093) nearest to `point` within `maxDistance`; on equal distance the wire
	// drawn last wins, as in elementAt. nullopt when there is none.
	CIRCUIT_SIMULATOR_API std::optional<WireVertexHit> wireVertexAt(const Definition& block, Id sheet, const QPointF& point,
																	double maxDistance = 0.3);
}
