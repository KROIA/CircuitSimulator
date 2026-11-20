// @file TST_m4Helpers.h
// @brief Helpers of the GUI M4 acceptance suite (T-124, TST_m4Acceptance.h, TST_m4DoneWhen.h): the star-delta
// documentation example opened through the ribbon, sheets by name, condition-based waits (no fixed sleeps), the
// Messages panel rows of a code, SVG and PDF file checks. Builds on the helpers of the M3 suite (TST_m3Helpers.h) and
// of the M4 unit-level GUI tests.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "UnitTest_Gui.h"
#include "ForeignInputGuard.h"
#include "tests/TST_m3Helpers.h"
#include "tests/TST_outputUi.h"
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTableWidget>
#include <QToolButton>
#include <functional>

namespace M4TestHelpers
{
	using namespace CircuitSimulator;

	// Library parts (stable ids of the shipped library).
	const QString kSupply = QStringLiteral("4b09b051-b238-513a-9539-39ffd9d43662");
	const QString kPushbuttonNo = QStringLiteral("bcdeff93-a58a-5773-b4ca-d4e99aea198d");
	const QString kCoil = QStringLiteral("1410d0ad-08bc-54da-8118-09f866f5b249");
	const QString kLamp = QStringLiteral("76be6b17-8096-53d4-bd53-6a2a5777b27a");

	// Waits until `condition` holds (events processed between the checks), at most `timeoutMs`. Generous by default:
	// it returns as soon as the condition holds, so a loaded machine only makes it slower, not fail.
	inline bool waitUntil(const std::function<bool()>& condition, int timeoutMs = 15000)
	{
		if (condition())
			return true;
		return UnitTest::Gui::waitFor([&condition]() {
			QApplication::processEvents();
			return condition();
		}, timeoutMs);
	}

	// Waits for the visible widget `name` of type T (a rebuilt form, a dialog shown later).
	template<typename T>
	T* waitFind(const QString& name, int timeoutMs = 15000)
	{
		T* found = nullptr;
		waitUntil([&]() {
			found = UnitTest::Gui::find<T>(name);
			return found != nullptr && found->isVisible();
		}, timeoutMs);
		return found && found->isVisible() ? found : nullptr;
	}

	inline QString idText(const QUuid& id)
	{
		return id.toString(QUuid::WithoutBraces);
	}

	inline const Definition* rootBlock(MainWindow& window)
	{
		const Project& project = window.session().context().project;
		return project.definition(project.root);
	}

	// Shows the window, unthreaded (sim.advance drives the time).
	inline bool show(MainWindow& window)
	{
		window.session().setThreaded(false);
		return ForeignInputGuardTestHelpers::showExposed(window);
	}

	// File > New through its action, as the ribbon button does; true once the root has a sheet.
	inline bool newProject(MainWindow& window)
	{
		if (!show(window) || !UnitTest::Gui::triggerAction(window.actionHub().action(QStringLiteral("file.new"))))
			return false;
		return waitUntil([&window]() {
			const Definition* root = rootBlock(window);
			return root && !root->sheets().empty();
		});
	}

	// The current sheet without paper and frame, so content may go anywhere (T-136).
	inline bool withoutFrame(MainWindow& window)
	{
		return window.session().run(QStringLiteral("sheet.setFormat"), { { "sheet", qulonglong(window.session().context().sheet) }, { "format", "none" } }).ok;
	}

	// File > Examples > <example> through the ribbon button "ribbon.file.example.<example>"; true once the root has
	// `sheets` sheets.
	inline bool openExample(MainWindow& window, const QString& example, std::size_t sheets)
	{
		if (!show(window) || !M3TestHelpers::clickRibbon(QStringLiteral("ribbon.tab.file"), QStringLiteral("file.example.") + example))
			return false;
		return waitUntil([&window, sheets]() {
			const Definition* root = rootBlock(window);
			return root && root->sheets().size() == sheets;
		});
	}

	// The star-delta documentation example (T-121): Power, Control and Lamps.
	inline bool openStarDeltaDoc(MainWindow& window)
	{
		return openExample(window, QStringLiteral("stardeltaDoc"), 3);
	}

	inline Id sheetNamed(const Definition& block, const QString& name)
	{
		for (const Sheet& sheet : block.sheets())
			if (sheet.name == name)
				return sheet.id();
		return 0;
	}

	// Shows the root's sheet `name` (its tab current) and fits it into the view; null when there is none.
	inline SheetView* showSheet(MainWindow& window, const QString& name)
	{
		const Definition* root = rootBlock(window);
		const Id sheet = root ? sheetNamed(*root, name) : 0;
		if (!sheet)
			return nullptr;
		SheetView* view = window.showLocation(window.session().context().project.root, sheet);
		if (!view)
			return nullptr;
		waitUntil([&window, view, sheet]() { return &window.sheetView() == view && view->sheet() == sheet && view->width() > 100; });
		view->fit();
		QApplication::processEvents();
		return view->sheet() == sheet ? view : nullptr;
	}

	// The instance on `sheet` of `block` whose device has `tag` and whose definition is `definition` (any when empty).
	inline Id instanceOf(const Definition& block, const QString& tag, const QString& definition = QString(), Id sheet = 0)
	{
		for (const Sheet& s : block.sheets())
		{
			if (sheet && s.id() != sheet)
				continue;
			for (const Instance& instance : s.instances())
			{
				const Device* device = block.device(instance.device());
				if (device && device->tag == tag && (definition.isEmpty() || instance.definition == QUuid::fromString(definition)))
					return instance.id();
			}
		}
		return 0;
	}

	inline QString tagOf(const Definition& block, Id instance)
	{
		const Instance* placed = block.instance(instance);
		const Device* device = placed ? block.device(placed->device()) : nullptr;
		return device ? device->tag : QString();
	}

	// The rows of the Messages panel with diagnostic `code`.
	inline int messageRows(const QString& code)
	{
		int count = 0;
		QTableWidget* table = UnitTest::Gui::find<QTableWidget>(QStringLiteral("messages.table"));
		for (int row = 0; table && row < table->rowCount(); ++row)
			if (table->item(row, 0) && table->item(row, 0)->data(Qt::UserRole).toString() == code)
				++count;
		return count;
	}

	// The rows of the Messages panel whose code starts with `prefix` ("erc.").
	inline int messageRowsWithPrefix(const QString& prefix)
	{
		int count = 0;
		QTableWidget* table = UnitTest::Gui::find<QTableWidget>(QStringLiteral("messages.table"));
		for (int row = 0; table && row < table->rowCount(); ++row)
			if (table->item(row, 0) && table->item(row, 0)->data(Qt::UserRole).toString().startsWith(prefix))
				++count;
		return count;
	}

	inline QByteArray contentOf(const QString& path)
	{
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	}

	inline QString textOf(const QString& path)
	{
		return QString::fromUtf8(contentOf(path));
	}

	// The non-empty lines of a text file (a CSV report).
	inline QStringList linesOf(const QString& path)
	{
		QString text = textOf(path);
		if (text.startsWith(QChar(0xFEFF)))
			text.remove(0, 1);
		QStringList lines;
		for (const QString& line : text.split(QLatin1Char('\n')))
			if (!line.trimmed().isEmpty())
				lines.append(line);
		return lines;
	}

	inline int formatVersionOf(const QString& path)
	{
		return QJsonDocument::fromJson(contentOf(path)).object().value(QStringLiteral("formatVersion")).toInt();
	}

	// The view's pixel at the grid point (the view grabbed now).
	inline QColor pixelAt(SheetView& view, const QPointF& grid)
	{
		const QImage image = view.grab().toImage();
		const QPointF at = view.toViewport(grid) * image.devicePixelRatio();
		return image.pixelColor(int(at.x()), int(at.y()));
	}

	// The view's pixels inside the grid rectangle (the view grabbed now).
	inline QImage pixelsIn(SheetView& view, const QRectF& rect)
	{
		const QImage image = view.grab().toImage();
		const qreal ratio = image.devicePixelRatio();
		const QRectF pixels(view.toViewport(rect.topLeft()) * ratio, view.toViewport(rect.bottomRight()) * ratio);
		return image.copy(pixels.toRect());
	}

	// Pixels within `tolerance` of `colour` inside `grid` as the view draws it now.
	inline int inkIn(SheetView& view, const QRectF& grid, const QColor& colour, int tolerance = 60)
	{
		return M3TestHelpers::colourInBox(view, grid, colour, tolerance);
	}

	// The first point of `area` (0.1 grid steps) where crossReferenceAt finds a text of `kind` pointing to `target`
	// (any target when 0) on `sheet` of the root; the layout decides where the texts go.
	inline std::optional<QPointF> findReference(MainWindow& window, Id sheet, const QRectF& area, CrossReferenceHit::Kind kind, Id target = 0,
												Id* found = nullptr)
	{
		const Definition* block = rootBlock(window);
		if (!block)
			return std::nullopt;
		const Project& project = window.session().context().project;
		for (double y = area.top(); y <= area.bottom(); y += 0.1)
			for (double x = area.left(); x <= area.right(); x += 0.1)
				if (const std::optional<CrossReferenceHit> hit = crossReferenceAt(project, *block, sheet, QPointF(x, y)))
					if (hit->kind == kind && (target == 0 || hit->target == target))
					{
						if (found)
							*found = hit->target;
						return QPointF(x, y);
					}
		return std::nullopt;
	}

	// Zoom 100 % with `grid` in the middle of the view.
	inline void showPoint(SheetView& view, const QPointF& grid)
	{
		view.setZoom(1, QPointF(view.width(), view.height()) / 2);
		view.setOrigin(grid - QPointF(view.width(), view.height()) / 2 / view.pixelsPerGrid());
		QApplication::processEvents();
	}

	// Places `definition` at (x, y) on the current sheet (or `sheet`) through edit.place (scene setup only); 0 when refused.
	inline Id place(ProjectSession& session, const QString& definition, int x, int y, Id sheet = 0)
	{
		QVariantMap args{ { "definition", definition }, { "x", x }, { "y", y } };
		if (sheet)
			args.insert(QStringLiteral("sheet"), qulonglong(sheet));
		const CommandResult placed = session.run(QStringLiteral("edit.place"), args);
		return placed.ok ? Id(placed.data.toULongLong()) : 0;
	}

	// A wire chain through edit.addWire (scene setup only).
	inline bool addWire(ProjectSession& session, const std::vector<QPoint>& points, Id sheet = 0)
	{
		QVariantList list;
		for (const QPoint& p : points)
			list.append(QVariant(QVariantList{ p.x(), p.y() }));
		QVariantMap args{ { "points", list } };
		if (sheet)
			args.insert(QStringLiteral("sheet"), qulonglong(sheet));
		return session.run(QStringLiteral("edit.addWire"), args).ok;
	}

	// Draws one wire chain with the armed wire tool through the grid points: a click on each, the last on a pin or a
	// wire, which ends the chain. True when the chain is closed and committed.
	inline bool drawWire(MainWindow& window, const std::vector<QPoint>& points)
	{
		SheetView& view = window.sheetView();
		WireTool* tool = dynamic_cast<WireTool*>(&view.tool());
		if (!tool)
			return false;
		const int before = window.session().undoStack().count();
		for (const QPoint& point : points)
			ParityTestHelpers::clickGrid(view, QPointF(point));
		return tool->chain().isEmpty() && waitUntil([&window, before]() { return window.session().undoStack().count() == before + 1; });
	}

	inline int steps(MainWindow& window)
	{
		return window.session().undoStack().count();
	}
}
