// @file SheetRenderer.h
// @brief Draws one sheet with QPainter (05-editor-architecture section 7): layers 1 (paper, grid), 2 (frame, zones,
// title block of a sheet with a format; T-104), 3 (sheet graphics and images; T-109), 4 (wires,
// junction dots), 5 (symbols with their animation values), 6 (text fields, tags, terminal designations, labels) and 7
// (simulation overlays: over-current marks, current flow, warning markers).
#pragma once

#include "model/SheetFormat.h"
#include "render/AnimationState.h"
#include "render/Theme.h"
#include "simulation/Runtime.h"
#include <QImage>
#include <QRectF>
#include <QSize>
#include <QTransform>
#include <memory>
#include <unordered_set>
#include <vector>

class QPainter;

namespace CircuitSimulator
{
	namespace Painting
	{
		struct CrossReferenceLayout;
		class Occupancy;
	}

	// "de" when the default locale (QLocale()) is German, else "en": the language of library texts drawn without one
	// given (the same default as the interface language).
	CIRCUIT_SIMULATOR_API QString defaultLanguage();

	// "Page 2 of 6" (translated, context CircuitSimulator::PageRenderer; German "Seite 2 von 6"): the page footer and the
	// title block's Page cell (T-166) of page `number` of the `count` pages of the document.
	CIRCUIT_SIMULATOR_API QString pageNumberText(int number, int count);

	// The painter maps grid units to the device: the caller sets the transform, the renderer draws in grid units.
	// Sizes follow the web app at 20 px per grid (wire 2 px = 0.1 grid, tag 12 px = 0.6 grid).
	//
	// A part is drawn from its symbol in the chosen standard (missing: IEC), rotated and mirrored with the instance;
	// texts stay upright. A block without a symbol is drawn from its appearance (blockSize() body with the title, the
	// image, a lead to every pin with the port name inside the edge, and the tag above the top-left corner; T-067);
	// its leads take the net colour while simulating like a symbol's. A part without a symbol is drawn as the
	// stand-in box of renderer v0; a missing definition
	// or one of an unknown kind (T-061) as a dashed placeholder in `warn`, marked "?". Text fields fill their templates from `{tag}`, the instance's parameters (else the
	// definition's defaults) and, while simulating, the part's signals. Terminal designations sit beside the leads
	// as in the web app; a symbol without a `{tag}` field gets the tag right of its bounds. A contact without a device
	// (isUnboundFollower()) shows "unbound" in `warn` where the tag goes (T-043).
	// Buses (T-081): the wires of a bus net (busNets()) are drawn with the theme's busWidth, in edit mode and while
	// simulating, and their junction dots with the radius busWidth (T-097; the plain dot's when larger); while
	// simulating a bus net is drawn in `ink` (it carries one potential per member), gets no flow dots,
	// and the potentials of its member 0 are the ones kept per point. A fan-out part without a symbol of its own is
	// drawn from its pins (a bus bar with a stub and the name per member). A net with a bus or domain mismatch gets a
	// warning sign in the middle of its first wire segment.
	// Sheet content (T-109): the sheet's graphics are drawn in layer 3, in list order, with the symbol shape code (no
	// rules evaluated; their text shapes follow setTextsVisible(); an image from the block's resources, decoded once
	// per content through resourceImage(), a missing or broken one as a dashed `warn` box with diagonals). Labels are
	// drawn in layer 6 per kind (Painting::labelLook(): net label underlined, page reference in a flag, potential with
	// a bar; an unknown kind as a dashed `warn` square with "?"): their lines take the net's stroke while simulating,
	// their texts are in `label` (DemiBold, tag size) and follow setTextsVisible().
	// Cross-references (T-111, D-045 Q2), from the T-107 engine (crossReferences()) and laid out once per content: under
	// each driver (a coil) its contact mirror, one column per contact kind present (main, NO, NC) headed by a contact
	// glyph, one row per pole "1.5 13-14", 0.4 grid below the drawing (symbolDrawingBounds(); below the tag when they
	// would overlap, T-134); "/1.3" (the first driver's place) 0.4 grid left of each follower's drawing; the partners
	// "/2.1" beyond each page reference's flag. The instance text `xref` (Instance::texts) moves a driver's mirror or a
	// follower's text by its offset or hides it. Tags are drawn as designations (deviceDesignation(): "-Q1",
	// "=A1+S2-Q1"). All in `label` at the terminal size, and only above the text zoom (setTextsVisible()).
	// Movable texts (T-134, D-055): a symbol text field and the tag move by the instance text of their key, the offset in
	// the part's own frame (it turns and mirrors with the part; the text stays upright). With one instance selected,
	// labelLinks() are drawn over the selection: an `hl` backdrop around each linked text and a dashed `hl` line to it
	// from the part (T-133).
	class CIRCUIT_SIMULATOR_API SheetRenderer
	{
	public:
		// `block` holds the sheet; all references must outlive the renderer.
		SheetRenderer(const Project& project, const Definition& block, Id sheet, const Theme& theme);

		// The frame to colour from (nullptr = edit mode) and the instance path of `block` in the frame's model.
		// Wires, junction dots and leads take their net's style (netStyle(): PE green with yellow dashes, N, M, the
		// nearest AC phase with its brightness on the frame's time, DC +, else `dead`); a stand-in box is filled with
		// `on` while its part's `on` signal is true. Layer 7: the frame's over-current segments are marked in `warn`
		// and a part with an active runtime condition (overvoltage, phase missing) gets a warning sign.
		void setFrame(const Frame* frame, const InstancePath& blockPath = {});
		// Current-flow dots (layer 7) on the wire segments and leads that carry current, offset by flowOffset() at
		// the frame's time. Off by default (print, export); the sheet view switches them (key C).
		void setFlowVisible(bool visible) { m_flowVisible = visible; }
		// The animation values to draw (kept by the view or run, updated per frame). nullptr while a frame is set:
		// the rules are evaluated from the frame alone, without transitions and with rate rules at their drawn
		// value (print, export, tests). Without a frame no rule is applied (edit mode).
		void setAnimation(const AnimationState* animation) { m_animation = animation; }
		// The symbol standard ("IEC", "ANSI"); a part without a symbol in it is drawn with its IEC symbol.
		void setSymbolStandard(const QString& standard) { m_standard = standard; }
		// The language library texts drawn on the sheet (block titles) are shown in, with "en" as the fallback
		// (localized()); the default is defaultLanguage(). The sheet view passes the interface language.
		void setLanguage(const QString& language) { m_language = language; }
		// The grid can be switched off (e.g. when zoomed out); the theme decides too.
		void setGridVisible(bool visible) { m_gridVisible = visible; }
		// Benchmark only (T-030): stand-ins at the web app's symbol complexity (about 8 strokes, 1 fill and 2 texts
		// per part: five more strokes inside the box and the first pin's name) for parts without a symbol.
		void setBenchSymbols(bool on) { m_benchSymbols = on; }
		// Texts (tags, symbol text fields, terminal designations, label texts and text graphics) can be switched off;
		// the sheet view does so at very low zoom (T-032).
		void setTextsVisible(bool visible) { m_textsVisible = visible; }
		// Selected instances and wires (T-041): instances get a backdrop in `sel` behind them (the web app's
		// backdrop, reaching 8 px left and right of the box and 4 px above and below, T-160), wires are drawn over in
		// `sel` at double width; selected labels and graphics get the backdrop around labelBounds() / graphicBounds()
		// (4 and 2 px, T-109). A single selected coil or contact (T-043): its
		// linked parts on the sheet (linkedInstances()) get a backdrop in `hl` and a dashed `hl` line from its origin.
		void setSelection(std::vector<Id> selection) { m_selection = std::move(selection); }
		// Page mode (layer 2, T-104), on by default: a sheet with a format (not `none`) is drawn on its paper
		// (sheetLayout()): the area around the paper in the theme's `desk`, the grid only in the drawing area, the
		// frame with zone ticks and labels in its margin (zoneRect()), and the title block of the sheet's layout (T-218:
		// none, the compact strips with the project's logo, or the ISO 7200-like block) filled from titleBlockFields()
		// (cached per block stamp). Its texts follow setTextsVisible(). Off, and on a
		// `none` sheet, the sheet is drawn exactly as without formats (no paper, grid everywhere).
		void setPageMode(bool on) { m_pageMode = on; }
		// The page the sheet is in the document (T-166; documentPages(), as the Pages panel, the PDF export and the
		// footer number it): the title block's Page cell shows pageNumberText(number, count). Count 0 (the default; a
		// sheet that is no page of the document) leaves the cell empty.
		void setDocumentPage(int number, int count)
		{
			m_pageNumber = number;
			m_pageCount = count;
		}

		// Draws everything that touches `visible` (grid units): paintStatic(), then paintDynamic().
		void paint(QPainter& painter, const QRectF& visible) const;
		// Layers 1 to 3 (paper and grid, frame and title block, sheet graphics): nothing in them depends on the frame,
		// the animation, the flow or the selection, so the sheet view keeps them in a StaticLayerCache (T-122).
		void paintStatic(QPainter& painter, const QRectF& visible) const;
		// The rest over paintStatic(): selection backdrops, wires and junction dots, symbols, texts, labels,
		// cross-references, simulation overlays. Each half starts from the painter state it is given.
		void paintDynamic(QPainter& painter, const QRectF& visible) const;

		// The line width `wire` is drawn with (grid units): the theme's busWidth on a bus net (busNets()), else the
		// wire width (2 px); on a logic net the width of its signal type's style (currentWireStyles(), T-233). Tests and
		// tools read it instead of pixels.
		double wireWidth(Id wire) const;

	private:
		friend class StaticLayerCache;	// reads what paintStatic() depends on for its key; bakes texts

		struct LayerText;
		struct BakeText;

		// Layer 2 of a sheet with paper: frame, zone ticks and labels, title block.
		void paintPage(QPainter& painter, const QRectF& visible, const SheetLayout& layout) const;
		// paintDynamic() without the layer-6 texts whose keys are in `baked` (already in the StaticLayerCache image).
		void paintDynamic(QPainter& painter, const QRectF& visible, const std::unordered_set<quint64>* baked) const;
		// The stand-in and symbol texts of layer 6 that touch `margin`, in drawing order (I-018).
		std::vector<LayerText> layerTexts(const QRectF& margin, const Painting::CrossReferenceLayout* references) const;
		// What paintDynamic() draws before the layer-6 and the cross-reference texts, in sheet coordinates (I-018); it
		// depends on the content, the selection, theme, symbol standard and language, not on the view.
		std::shared_ptr<const Painting::Occupancy> occupancy() const;
		// Every layer-6 and cross-reference text of the sheet in drawing order, with its box (I-024): what bakeable()
		// chooses from. It depends on what occupancy() depends on, the text switch, the tag scheme and the bench symbols,
		// not on the view. Empty outside a GUI application (the boxes need the fonts).
		std::vector<BakeText> sheetTexts() const;
		// The indices of the `texts` that may be drawn before the rest of paintDynamic() with the same pixels (I-018),
		// in drawing order: their content does not depend on the frame, and nothing drawn before them (`occupied`, the
		// texts not chosen) comes within `reach` (grid units, two device pixels of antialiasing) of their box. Chosen
		// over the whole sheet (I-024), so the choice is the same for every scroll position.
		static std::vector<std::size_t> bakeable(const std::vector<BakeText>& texts, const Painting::Occupancy& occupied, double reach);
		// Draws over paintStatic() the `chosen` texts whose box, grown by `grow` (grid units), touches `area`.
		void bakeTexts(QPainter& painter, const std::vector<BakeText>& texts, const std::vector<std::size_t>& chosen, const QRectF& area,
					   double grow) const;

		const Project& m_project;
		const Definition& m_block;
		Id m_sheet;
		const Theme& m_theme;
		const Frame* m_frame = nullptr;
		InstancePath m_blockPath;
		const AnimationState* m_animation = nullptr;
		QString m_standard = QStringLiteral("IEC");
		QString m_language = defaultLanguage();
		bool m_gridVisible = true;
		bool m_benchSymbols = false;
		bool m_textsVisible = true;
		std::vector<Id> m_selection;
		bool m_flowVisible = false;
		bool m_pageMode = true;
		int m_pageNumber = 0;
		int m_pageCount = 0;
	};

	// The static layers of a sheet view kept as an image (T-122, 05 section 8 step 2): paint() draws like
	// SheetRenderer::paint(), pixel for pixel, but takes layers 1 to 3 (paintStatic()) from an image of the painter's
	// whole device, drawn again only when its key changes: the block (id and content stamp), the stamps of the
	// project's definitions, the sheet, the project's title-block properties, the document page (setDocumentPage()), grid pitch and tag scheme, the block
	// name, the theme, the symbol standard, the grid, text and page switches, the language, the selection, the
	// painter's world transform (zoom and scroll), the device size and its devicePixelRatio. Frames, animation and flow
	// do not touch it. The image is opaque ARGB32 premultiplied, as the raster backing store.
	// Texts (I-018): the image also holds the layer-6 texts that come out the same drawn early (bakeTexts(): stand-in
	// and symbol texts without a signal, cross-reference texts, where nothing drawn before them in paintDynamic()
	// comes within a device pixel of their box: wires, junction dots, symbols by their outlines or, animated, by all
	// their rules can reach, backdrops, labels and mirrors, texts not baked); paint() then leaves them out of the
	// dynamic half. Their glyphs cost about 8 us each per frame, mostly the blending. What they must not touch
	// (SheetRenderer::occupancy()) and the sheet's texts with their boxes (SheetRenderer::sheetTexts(), I-024) are kept
	// until the content, selection, theme, standard or language changes; which texts are baked is chosen again only
	// on a zoom, over the whole sheet, so it does not depend on the scroll position.
	// Scroll (I-024): when only the translation changed, by whole device pixels and less than half the image, the image
	// is shifted and only the strips it exposed are drawn, each with kScrollMargin device pixels more on its inner side
	// (the old image's edge) in a small image of its own, so no pixel lies near an edge the whole image does not have.
	// Qt's rasterizer is not exactly translation-invariant (a glyph's sub-pixel position, the pattern start of a thin
	// dashed line where the device clips it), so a shifted image may differ from a whole redraw in a few pixels.
	// Prebuild (I-039): prepare() draws the image a view will need under a given world transform, device size and ratio
	// without a painter (the sheet view does so for the next wheel zoom while idle); matches() tells whether paint()
	// would take an image as it is, and adopt() takes over another cache's image with what goes with it.
	class CIRCUIT_SIMULATOR_API StaticLayerCache
	{
	public:
		void paint(QPainter& painter, const SheetRenderer& renderer, const QRectF& visible);
		// The image for a device of `pixels` device pixels at `ratio` whose painter has the world transform
		// `transform` (logical pixels; the ratio is applied after it), drawn now as paint() would draw it.
		void prepare(const SheetRenderer& renderer, const QTransform& transform, const QSize& pixels, qreal ratio);
		// paint() on such a device would take the image as it is (nothing drawn).
		bool matches(const SheetRenderer& renderer, const QTransform& transform, const QSize& pixels, qreal ratio) const;
		// Takes the image of `other` and what was chosen for it (its counters stay); `other` is cleared.
		void adopt(StaticLayerCache& other);
		// Drops the image (a hidden view); the next paint() draws it again.
		void clear();
		// The image is drawn (prepare() or paint() ran since the last clear()).
		bool hasImage() const { return !m_image.isNull(); }
		// The transform, device pixels and ratio of a painter: what paint() and prepare() take.
		static QSize devicePixels(const QPainter& painter, qreal* ratio);
		// Test hook: how often the static layers were drawn into the whole image.
		std::size_t renders() const { return m_renders; }
		// Test hook: how often the image was shifted and only its new strips drawn (I-024).
		std::size_t scrolls() const { return m_scrolls; }
		// Test hook: how many texts the image holds (I-018).
		std::size_t bakedTexts() const { return m_baked.size(); }

		// Device pixels a scroll draws again beside the strip it exposed (I-024).
		static constexpr int kScrollMargin = 16;

	private:
		// A text is drawn into the image (and left out of the dynamic half) when its box, grown by this many bake
		// reaches (two device pixels each), touches the image: room for glyphs reaching past their box (I-024).
		static constexpr double kBakeGrow = 4;

		struct Key
		{
			const Project* project = nullptr;
			QUuid block;
			quint64 stamp = 0;
			Id sheet = 0;
			LocalizedText blockName;
			ProjectProperties properties;
			double gridMm = 0;
			const Theme* theme = nullptr;
			bool grid = false;
			bool texts = false;
			bool pageMode = false;
			int pageNumber = 0;
			int pageCount = 0;
			QString language;
			QTransform transform;
			QSize pixels;
			qreal devicePixelRatio = 1;
			// What the baked texts depend on besides (I-018).
			std::vector<quint64> revisions;	// every definition of the project, in map order
			TagScheme tags;
			QString standard;
			std::vector<Id> selection;
			bool benchSymbols = false;
			QString unbound;	// the translated "unbound"
			std::shared_ptr<const Painting::CrossReferenceLayout> references;

			bool operator==(const Key& other) const;
			// Equal but perhaps for the world transform.
			bool sameButTransform(const Key& other) const;
			// Equal in what SheetRenderer::occupancy() depends on.
			bool sameContent(const Key& other) const;
			// Equal in what SheetRenderer::sheetTexts() depends on.
			bool sameTexts(const Key& other) const;
		};

		Key keyOf(const SheetRenderer& renderer, const QTransform& transform, const QSize& pixels, qreal ratio) const;
		// Draws the image again for `key` (a scroll shifts it): the work of paint() when the key changed.
		void update(const SheetRenderer& renderer, Key key);
		// Draws the static layers and the chosen texts into `image` (device pixels, cleared here), whose top-left is the
		// device pixel `offset` of the view under `key`.
		void drawStatic(const SheetRenderer& renderer, const Key& key, QImage& image, const QPoint& offset) const;
		// Shifts the image by `shift` device pixels and draws the strips it exposed (I-024).
		void scroll(const SheetRenderer& renderer, const Key& key, const QPoint& shift);

		Key m_key;
		QImage m_image;
		std::unordered_set<quint64> m_baked;	// keys of the texts in m_image
		std::shared_ptr<const Painting::Occupancy> m_occupied;	// for the key m_occupiedKey
		Key m_occupiedKey;
		std::shared_ptr<const std::vector<SheetRenderer::BakeText>> m_texts;	// for the key m_textsKey (I-024)
		Key m_textsKey;
		std::vector<std::size_t> m_chosen;	// the texts of m_texts baked at m_chosenReach
		double m_chosenReach = -1;
		std::size_t m_renders = 0;
		std::size_t m_scrolls = 0;
	};

	// Glyph warm-up (I-039): draws band `index` of `count` (horizontal bands of whole device pixels) of what a device of
	// `pixels` device pixels at `ratio` under the world transform `transform` shows of `renderer`'s sheet into a
	// throwaway image of the raster backing store's format. Qt's raster engine keeps the glyphs it rasterizes per font
	// and scale (the translation does not count), so a view that draws the sheet at that scale afterwards finds its
	// texts' glyphs cached; nothing else is kept. The sheet view calls it for the next wheel zoom while idle, one band
	// per event loop pass.
	CIRCUIT_SIMULATOR_API void warmGlyphs(const SheetRenderer& renderer, const QTransform& transform, const QSize& pixels, qreal ratio, int index,
										  int count);

	// The junction dots of a sheet (web app draw()): the grid points where 3+ connections meet, sorted by x, then y.
	// Each segment end and each pin counts 1, a segment end inside another segment counts 2 more. A net label or a
	// potential (T-109) carries its net on like a wire: it counts 2 where a wire touches its point (a segment end there
	// or the segment running through), else 1 like a pin; so such a label on a wire end, a corner or inside a segment
	// draws a dot, one on a pin without a wire does not. A page reference always counts 1 (I-017): on a wire end it
	// draws no dot (its arrow tip marks the end), at a corner, inside a segment or on a wired pin it does. Empty for an
	// unknown sheet. Cached per sheet (T-060): computed again only when `block` or a definition of `project` changed,
	// which their Definition::stamp() tells.
	CIRCUIT_SIMULATOR_API std::shared_ptr<const std::vector<QPoint>> junctionDots(const Project& project, const Definition& block,
																				  Id sheet);

	// A text template of an instance's symbol filled in: "{tag}" is the device's designation (deviceDesignation() on the
	// instance's sheet: "-Q1", "=A1+S2-Q1"; T-111), or `tag` when given (the renderer passes its cached one), "{key}" the
	// instance's parameter (else the definition's default), else, with a frame, the part's signal; any other name is
	// empty. On a Port part "{name}" is the name of the block pin it makes (pinOf(): its default name IN1, OUT1, ... when
	// unnamed). Numbers are written without trailing zeros ("24", "0.5"); a number parameter below 0.01 or from 10000 up
	// in engineering units, its SI prefix joined to the unit after one space: "{capacitance} F" reads "10 µF" (T-181).
	CIRCUIT_SIMULATOR_API QString instanceText(const Project& project, const Definition& block, const Instance& instance,
											   const QString& text, const Frame* frame = nullptr, const InstancePath& blockPath = {},
											   const QString* tag = nullptr);

	// The area `area` (grid units) of a sheet drawn into an opaque image at `pixelsPerGrid`, always in the print
	// theme whatever the app theme is (A15; T-050): the entry point for copy as image (B8). No selection, no flow
	// dots. Without `frame` (the default) in edit mode: the rest position. With a frame (copy as image while
	// simulating, D-061 G4) the live state of `blockPath` in it: contact positions, energised colours, value texts
	// (SheetRenderer::setFrame; the rules evaluated from the frame alone). Null for an empty area. `pageMode` (T-104)
	// draws the paper, frame and title block of a sheet with a format (SheetRenderer::setPageMode); off by default,
	// so a copied selection shows only its content. Document pages (export and print) are drawn by paintPage()
	// (PageRenderer.h), always at rest.
	CIRCUIT_SIMULATOR_API QImage renderSheetImage(const Project& project, const Definition& block, Id sheet, const QRectF& area,
												  double pixelsPerGrid, bool pageMode = false, const Frame* frame = nullptr,
												  const InstancePath& blockPath = {});

	// The same as SVG text (QSvgGenerator; copy as image): `area` maps to a view box of its size at `pixelsPerGrid`.
	// Empty for an empty area.
	CIRCUIT_SIMULATOR_API QByteArray renderSheetSvg(const Project& project, const Definition& block, Id sheet, const QRectF& area,
													double pixelsPerGrid, bool pageMode = false, const Frame* frame = nullptr,
													const InstancePath& blockPath = {});

	// The image of `resource` decoded (PNG, JPEG, GIF, ... as the Qt image plug-ins allow; SVG rendered to 512 px on its
	// long side); null when it is empty or does not decode. Decoded once per content (T-109): kept in a cache of 32
	// images keyed by the data's hash (qHash), size and kind, so the block appearance image, image shapes of symbols and
	// sheet image graphics showing the same bytes share one decode, and a frame costs a lookup.
	CIRCUIT_SIMULATOR_API QImage resourceImage(const Resource& resource);
	// How many resources resourceImage() has decoded since the start (test hook: a cache hit does not count).
	CIRCUIT_SIMULATOR_API std::size_t decodedImageCount();

	// Flow dots on a raster device (I-018: the sheet view, images; print, PDF and SVG stroke them as before) are copied
	// from small images drawn once per sub-pixel phase (an eighth of a device pixel in x and y) with the same pen,
	// instead of stroked one by one. Test hook: off draws them stroked (on by default).
	CIRCUIT_SIMULATOR_API void setFlowDotStampsEnabled(bool on);
	// Junction dots on a raster device are copied from stamps the same way (I-024; one coverage mask set per radius and
	// scale, coloured per net colour); print, PDF and SVG fill them as ellipses. Test hook: off fills them as ellipses
	// (on by default).
	CIRCUIT_SIMULATOR_API void setJunctionDotStampsEnabled(bool on);
	// The glow of a lit lamp (T-163) on a raster device is copied from an image of it drawn once per place, transform,
	// colour and strength (T-184, I-038), with the same pixels as the radial gradient drawn directly; a glow is given
	// its image the second time it is drawn the same, so zoom frames draw it directly. Print, PDF and SVG draw the
	// gradient. Test hook: off draws every glow directly (on by default).
	CIRCUIT_SIMULATOR_API void setGlowStampsEnabled(bool on);
	// Test hook: how many glows were copied from their image since the start.
	CIRCUIT_SIMULATOR_API std::size_t glowStampsDrawn();
	// Grid dots on an ARGB32_Premultiplied image (the static-layer cache's) are written straight into its pixels with
	// exactly the values the raster engine's antialiased fillRect() gives them, without its cost per dot (I-039); other
	// devices, and dots at the image's edge, go through fillRect(). Test hook: off fills every dot (on by default).
	CIRCUIT_SIMULATOR_API void setDirectGridEnabled(bool on);
	// Upright texts on a raster device are laid out once per text, font and device kind and drawn from that layout,
	// exactly as QPainter::drawText() draws them (I-039: a zoom no longer lays out every text again); print, PDF and SVG,
	// texts over one line or wider than their box call drawText(). Test hook: off calls drawText() for every text (on by
	// default).
	CIRCUIT_SIMULATOR_API void setTextLayoutCacheEnabled(bool on);

	// The symbol of `definition` in `standard` (else IEC) drawn to fit a transparent image of `size` with a small
	// margin, in its drawn state (no text fields, no animation); a part without a symbol shows its stand-in box, a
	// block without one its appearance (body, title, image, pins with their names). A block's pins come from the Port
	// parts on its sheets: `source` (the project or library the block is listed from) supplies the definitions its
	// sheets use; without it the block shows no pins. The title is in `language` (empty: defaultLanguage()).
	CIRCUIT_SIMULATOR_API QImage renderThumbnail(const Definition& definition, const QSize& size,
												 const Theme& theme = Theme::get(Theme::Kind::Light),
												 const QString& standard = QStringLiteral("IEC"), const Project* source = nullptr,
												 const QString& language = QString());
}
