// @file SymbolPainter.h
// @brief Internal drawing helpers shared by the sheet renderer and thumbnails: pens, upright texts and symbols with
// their animation values (02-definition-format section 7, 04-file-format section 2b). All sizes in grid units.
#pragma once

#include "model/Binding.h"
#include "model/Definition.h"
#include "render/AnimationState.h"
#include "render/Theme.h"
#include <QFont>
#include <QImage>
#include <QLineF>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QTransform>
#include <map>

namespace CircuitSimulator
{
	namespace Painting
	{
		// Sizes in grid units, from the web app's pixels at 20 px per grid.
		constexpr double kPixel = 1.0 / 20.0;
		constexpr double kLineWidth = 2 * kPixel;
		constexpr double kLogicWireScale = 0.7;	// a logic wire's and a logic lead's width, of the plain width (T-201, D-065 Q6)
		constexpr double kShapeTextSize = 10 * kPixel;	// text shapes with size 0
		constexpr double kLabelSize = 12 * kPixel;		// text fields with size 0 other than the tag
		// Print sizes at 2.5 mm per grid (D-061 G2, T-189): device tags 2.5 mm, terminal designations 1.8 mm.
		constexpr double kTagSize = 1.0;				// the device tag ({tag} field with size 0, a stand-in's tag)
		constexpr double kTerminalSize = 0.72;			// terminal designations (between whole pixels: laid out finer)
		constexpr double kPinNameSize = 9 * kPixel;		// pin names of a block's drawn appearance and of a stand-in
		constexpr double kTagGap = 6 * kPixel;			// a stand-in's tag, or a symbol's without a {tag} field, from the box

		// The label of a contact without a device (web app drawComp()), drawn where the tag goes.
		QString unboundText();
		// The offset of the instance text `key` (Instance::texts; T-134, D-055) in the part's own frame; null when the
		// instance has none.
		QPointF labelOffset(const Instance& instance, const QString& key);
		// The instance text `key` is hidden.
		bool labelHidden(const Instance& instance, const QString& key);
		// The symbol an instance is drawn with: its definition's, a block's appearance or a fan-out's (built once into
		// `generated`); nullptr for a stand-in box. `busWidth` is the fan-out bar's width.
		const Symbol* drawnSymbol(const Project& project, const Definition* definition, const QString& standard, const QString& language,
								  double busWidth, std::map<QUuid, Symbol>& generated);

		// How a line is stroked: a colour with an opacity (an AC phase's brightness), and PE's yellow dashes on top.
		struct Stroke
		{
			QColor colour;
			bool pe = false;
			double alpha = 1.0;
			bool dashed = false;	// a logic net at Z (T-201): dashed
			bool logic = false;		// a logic net while simulating (T-201): a lead is kLogicWireScale as wide
			QList<qreal> dashes;	// a typed logic wire's pattern (T-233, wireDashes()) in pen widths; empty = solid
		};

		QPen linePen(const QColor& colour, double width = kLineWidth);

		// Strokes `draw` once, and for PE a second time in yellow dashes (web app strokeStyled()).
		template <typename Draw>
		void stroked(QPainter& painter, const Stroke& stroke, const Theme& theme, Draw draw, double width = kLineWidth)
		{
			QColor colour = stroke.colour;
			if (stroke.alpha < 1.0)
				colour.setAlphaF(float(colour.alphaF() * stroke.alpha));
			QPen pen = linePen(colour, width);
			if (stroke.dashed)
			{
				pen.setCapStyle(Qt::FlatCap);
				pen.setDashPattern({ 3, 2 });	// in pen widths
			}
			else if (!stroke.dashes.isEmpty())
			{
				pen.setCapStyle(Qt::FlatCap);
				pen.setDashPattern(stroke.dashes);
			}
			painter.setPen(pen);
			draw();
			if (!stroke.pe)
				return;
			QPen dashes = linePen(theme.peY, width);
			dashes.setCapStyle(Qt::FlatCap);
			dashes.setDashPattern({ 3, 3 });	// 6 px on, 6 px off at a 2 px line
			painter.setPen(dashes);
			draw();
		}

		// Schematic fonts by pixel size (at 20 px per grid) and weight, built once per paint.
		class Fonts
		{
		public:
			const QFont& get(int pixelSize, QFont::Weight weight);

		private:
			QString m_family = Theme::fontFamily();
			std::map<std::pair<int, int>, QFont> m_fonts;
		};

		// The anchor of a text after the part is mirrored and turned by `quarterTurns` (clockwise), so the text keeps
		// to the same side of the part: a left-anchored tag right of the part hangs below it when turned by 90.
		TextAnchor orientAnchor(TextAnchor anchor, int quarterTurns, bool mirrored);

		// Draws `text` upright at `at` (grid units in the frame of `base`, the painter's transform of the sheet),
		// turned by `angle` degrees clockwise, with its `anchor` point at `at`. `size` is the text height in grid units.
		void drawUprightText(QPainter& painter, Fonts& fonts, const QTransform& base, const QPointF& at, const QString& text,
							 TextAnchor anchor, double size, QFont::Weight weight, const QColor& colour, double angle = 0.0);

		// What a symbol is drawn with besides its shapes.
		struct SymbolContext
		{
			const Theme* theme = nullptr;
			Fonts* fonts = nullptr;
			QTransform base;					// the painter's transform of the sheet (upright texts)
			int quarterTurns = 0;				// the instance's rotation / 90
			bool mirrored = false;
			const AnimationState* animation = nullptr;	// nullptr: drawn values
			const InstancePath* path = nullptr;		// key of the instance in `animation`
			Id instance = 0;
			// While simulating: pin positions (symbol coordinates) and their net stroke. A solid ink line or polyline
			// that starts or ends on a pin is that pin's lead and takes the stroke, unless a rule drives its stroke.
			// The stroke carries on, in drawing order, to such lines that start or end where a line coloured before
			// ends (a contact's blade at its pivot, an NC contact's seat), also inside groups.
			std::vector<std::pair<QPointF, Stroke>> leads;
			// The resources image shapes name (the definition's; T-109). nullptr or an id not found: the placeholder.
			const std::vector<Resource>* resources = nullptr;
			// Text shapes are drawn (sheet graphics follow the view's text zoom threshold; T-109).
			bool texts = true;
			// The value of the part's colour parameter (T-163, partColour()): the tokens "tint" and "tintLit" and the
			// glow use it; invalid = the theme's lamp colour.
			QColor partColour;
		};

		// Colour tokens of a part's own colour (T-163): its colour parameter (ParameterDecl::format "colour") at
		// kTintAlpha ("tint", the drawn fill) or kTintLitAlpha ("tintLit", lit while simulating). The syntax of a theme
		// token, so older readers load them (and draw no fill).
		constexpr const char* kTintToken = "tint";
		constexpr const char* kTintLitToken = "tintLit";
		constexpr double kTintAlpha = 0.35;
		constexpr double kTintLitAlpha = 0.9;
		// How far the glow of a lit circle (rule target glow) reaches, in multiples of its radius.
		constexpr double kGlowReach = 2.4;
		// The colour of `token` on a symbol drawn with `context`: the part's tint tokens, else the theme's token.
		QColor tokenColour(const SymbolContext& context, const QString& token);
		// The colour an instance of `definition` is drawn in: the value of its first colour parameter on `instance`
		// (nullptr: the default), invalid when the definition has no colour parameter or the value is no "#rrggbb".
		QColor partColour(const Definition* definition, const Instance* instance);

		// Draws the shapes of `symbol`; the painter maps symbol coordinates (the instance's move, rotation and mirror
		// already applied). Unknown shapes are skipped. An image shape shows its resource (resourceImage()) fitted into
		// its corners, keeping the aspect ratio; without the resource, or when it does not decode, a dashed `warn` box
		// with its diagonals (T-109).
		void drawSymbol(QPainter& painter, const Symbol& symbol, const SymbolContext& context);
		// Draws one shape the same way (a sheet graphic, layer 3; T-109): no rules are evaluated without an animation.
		void drawShape(QPainter& painter, const SymbolShape& shape, const SymbolContext& context);

		// The IEC delay mark (D-061 G3, T-190; IEC 60617 S00243-S00246, 08 section 3.4) on a contact blade from `pivot`
		// to `tip`, `scale` times its symbol size: two parallel strokes kDelayMarkGap apart, level, around the middle of
		// the blade, kDelayMarkLength long towards the operator side (-x), ending on an arc of radius kDelayMarkRadius.
		// The operation moves the blade towards +x; the movement towards the arc's centre is the delayed one:
		//   - on-delay: the arc bulges away from the blade, "(=" left of it (the operation is delayed);
		//   - off-delay: the arc bulges towards the blade, ")=" (the return is delayed).
		// The same for make and break contacts. Empty for ContactDelay::None or a level blade.
		constexpr double kDelayMarkGap = 0.2;
		constexpr double kDelayMarkLength = 0.4;
		constexpr double kDelayMarkRadius = 0.25;
		std::vector<SymbolShape> delayMarkShapes(const QPointF& pivot, const QPointF& tip, ContactDelay delay, double scale = 1.0);
		// `symbol` with the delay mark on its blade nearest the operator (T-190): of the top-level groups with a rotation
		// rule and a line from the group's pivot (a moving blade), the one with the leftmost pivot; the mark is appended to
		// that group, so it turns with the blade while simulating and the rule order stays. `symbol` unchanged for
		// ContactDelay::None or without a blade.
		Symbol delayedContactSymbol(const Symbol& symbol, ContactDelay delay);

		// The outline of a line, polyline, rect, circle or arc shape in its own coordinates; empty for other types.
		QPainterPath shapeOutline(const SymbolShape& shape);

		// The box drawUprightText() fills with `text` (grid units): its width from the schematic font's metrics (an
		// estimate of 0.6 `size` per character without a QGuiApplication), turned by `angle` around `at`.
		QRectF uprightTextBox(const QPointF& at, const QString& text, TextAnchor anchor, double size, QFont::Weight weight, double angle = 0.0);
		// The size a symbol's text field is drawn at: its own, else the tag's for a {tag} field, else kLabelSize.
		double fieldTextSize(const SymbolText& field);
		// The angle a text shape with `angle` is drawn at on an unturned, unmirrored part: never upside down
		// (-90 < result <= 90).
		double uprightAngle(double angle);

		// How a label is drawn (T-109), in sheet coordinates. The text runs from the label's point in the direction of
		// its rotation (0 right, 90 down, 180 left, 270 up); horizontally it stays level, vertically it reads top to
		// bottom (turned by 90, like an angled symbol text).
		//   - net label: a line under the text, from the point along the direction;
		//   - page reference: a filled arrow tip from the point (the wire end) into a closed flag around the text, the
		//     flag's tip pointing away from the point; its name always level, a vertical flag as wide as the name (I-017);
		//   - potential: a stub with a bar across its end, the text beyond the bar;
		//   - unknown kind: a dashed square around the point, "?" as its text (drawn in `warn`).
		struct LabelLook
		{
			QPolygonF line;			// stroked; closed for a page reference and an unknown kind
			bool closed = false;
			QPolygonF arrow;		// page reference: the filled arrow tip into the flag; else empty
			QLineF bar;				// potential: the bar across the stub's end; else null
			QPointF textAt;
			TextAnchor anchor = TextAnchor::Center;
			double angle = 0.0;		// 0 or 90
			QString text;
			QRectF bounds;			// line, arrow, bar and text box
		};
		// Label texts: the tags' size and weight.
		constexpr double kLabelTextSize = kLabelSize;
		constexpr QFont::Weight kLabelWeight = QFont::DemiBold;
		LabelLook labelLook(const Label& label);
		// A cheap upper bound of how far a label's drawing reaches from its point (culling before labelLook()).
		double labelReach(const Label& label);

		// Unit direction from a pin into the part: along the lead that starts or ends on the pin, else towards the
		// middle of the bounds along the main axis.
		QPointF leadDirection(const Symbol& symbol, const QPointF& pin);
		// A contact or switch (behaviour Contact or Selector) whose symbol puts its tag left of it (a "{tag}" field
		// anchored right; T-216, Review 3 item 5): its terminal designations go right of the leads, away from the tag,
		// and its "/1.3" goes under the tag. Every other part, and an older contact symbol with the tag on the right,
		// keeps them on the left. In the part's frame: a mirrored instance swaps both sides.
		bool tagLeftOfContact(const Definition& definition, const Symbol& symbol);
		// The inner end of the lead (a top-level line or polyline starting or ending on `pin`): the line's other end,
		// the polyline's next point; `pin` itself when there is no lead.
		QPointF leadEnd(const Symbol& symbol, const QPointF& pin);

		// The symbol of a block without one of its own, from its appearance (02 section 7, T-067), in symbol
		// coordinates (origin = top-left corner of the body):
		//   - the body (0, 0)-(size) filled with `fill`; bounds = the body;
		//   - a lead from each pin (pinsOf(), one grid outside) to the body edge, with the port name inside the edge;
		//   - the title (appearance title in `language`, else the definition's name) in the middle of the body, or at
		//     its top when the block has an image (blockImageArea());
		//   - a text field "tag" ("{tag}") above the top-left corner.
		// Names and title are text shapes: upright, not templates.
		Symbol blockSymbol(const Definition& block, const std::vector<PinDecl>& pins, const QSize& size, const QString& language);
		// The symbol of a fan-out part (behaviour FanOut, model/Bus.h) without one of its own (T-081): a vertical bus bar
		// at x = 0 reaching 0.4 grid past the outermost pin rows, the bus pin's lead to it, both `busWidth` wide; one stub
		// from each member pin to the bar (a lead: it takes the member's net colour while simulating) with the member's
		// name above it; a text field "tag" ("{tag}") above the bar. Bounds: x -1 to 1 (the pins sit one grid outside),
		// the bar's height. `pins`: pinsOf() of the part; the bus pin is the one with a busType.
		Symbol fanOutSymbol(const std::vector<PinDecl>& pins, double busWidth);
		// True for a part with behaviour FanOut.
		bool isFanOut(const Definition& definition);
		// Where blockSymbol() leaves room for the image, in symbol coordinates.
		QRectF blockImageArea(const std::vector<PinDecl>& pins, const QSize& size);
		// The appearance image of a block decoded (PNG, JPEG, GIF, ... as the Qt image plug-ins allow; SVG rendered to
		// 512 px on its long side); null when it has none or it does not decode. Decoded images are cached by their
		// data, so a frame costs a lookup.
		QImage blockImage(const Definition& block);
		// Draws `image` upright and centred in `area` (sheet coordinates of the painter's transform), keeping its
		// aspect ratio.
		void drawImageFitted(QPainter& painter, const QImage& image, const QRectF& area);
	}
}
