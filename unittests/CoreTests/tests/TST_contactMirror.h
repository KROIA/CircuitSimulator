// @file TST_contactMirror.h
// @brief Tests of the contact mirror placeholder (T-220, Review 3 items 9 and 10): the symbol key `mirror {at, shown}`
// and the instance text key `shown` round-trip and are written only when set, so older files keep their bytes; the
// layout puts the mirror at the symbol's `at`; a symbol hiding its mirror by default hides it on the sheet while an
// instance's `shown` still shows it (and `hidden` wins); edit.setInstanceText {shown}.
#pragma once

#include "CircuitSimulator.h"
#include "UnitTest.h"
#include "tests/TST_crossReferenceRender.h"
#include "tests/TST_file.h"
#include "tests/TST_sheetContent.h"
#include <QFile>
#include <QTemporaryDir>
#include <cmath>

namespace ContactMirrorTestHelpers
{
	using namespace CircuitSimulator;
	using namespace CrossReferenceTestHelpers;

	// The coil part of the fixture (copied from the library) and its IEC symbol.
	inline Symbol& coilSymbol(Fixture& f)
	{
		return f.project.definition(stableId("coil"))->symbols.at(QStringLiteral("IEC"));
	}

	// The coil's contact mirror as drawn on sheet 1; nullopt when it is not drawn.
	inline std::optional<InstanceLabel> coilMirror(const Fixture& f)
	{
		for (const InstanceLabel& label : instanceLabels(f.project, *f.project.definition(f.root), f.sheet1, QStringLiteral("IEC"), f.coil))
			if (label.kind == InstanceLabel::Kind::ContactMirror)
				return label;
		return std::nullopt;
	}

	// A session on the fixture (saved to `dir` and opened).
	inline bool openFixture(ProjectSession& session, const Fixture& f, const QTemporaryDir& dir)
	{
		const QString path = dir.filePath(QStringLiteral("mirror.csim"));
		QFile file(path);
		if (!file.open(QIODevice::WriteOnly))
			return false;
		file.write(writeProject(f.project));
		file.close();
		return session.run(QStringLiteral("file.open"), { { "path", path } }).ok;
	}
}

class TST_contactMirror : public UnitTest::Test
{
	TEST_CLASS(TST_contactMirror)
public:
	TST_contactMirror()
		: Test("TST_contactMirror")
	{
		ADD_TEST(TST_contactMirror::formatRoundTrip);
		ADD_TEST(TST_contactMirror::olderFilesKeepTheirBytes);
		ADD_TEST(TST_contactMirror::layoutUsesAt);
		ADD_TEST(TST_contactMirror::hiddenByDefault);
		ADD_TEST(TST_contactMirror::setInstanceTextShown);
	}

private:
	// mirror {at, shown} of a symbol and an instance text's `shown` are read back as written.
	TEST_FUNCTION(formatRoundTrip)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ContactMirrorTestHelpers;

		Symbol symbol;
		symbol.bounds = QRectF(-1, -2, 2, 4);
		symbol.mirror = SymbolMirror{ QPointF(-3, 2.4), false, {} };
		const QJsonObject json = writeSymbolJson(symbol);
		TEST_ASSERT(json.contains(QStringLiteral("mirror")));
		const QJsonObject mirror = json.value(QStringLiteral("mirror")).toObject();
		TEST_COMPARE(mirror.value(QStringLiteral("at")).toString(), QString("-3,2.4"));
		TEST_ASSERT(mirror.value(QStringLiteral("shown")).isBool() && !mirror.value(QStringLiteral("shown")).toBool());
		Symbol read;
		Diagnostic error;
		TEST_ASSERT(readSymbolJson(json, read, error));
		TEST_ASSERT(read == symbol);

		// Only `shown`: the default place.
		symbol.mirror = SymbolMirror{ std::nullopt, false, {} };
		TEST_ASSERT(!writeSymbolJson(symbol).value(QStringLiteral("mirror")).toObject().contains(QStringLiteral("at")));
		TEST_ASSERT(readSymbolJson(writeSymbolJson(symbol), read, error) && read == symbol && !read.mirror->at);

		// Unknown keys inside `mirror` are kept (T-022).
		QJsonObject extended = writeSymbolJson(symbol);
		QJsonObject withExtra = extended.value(QStringLiteral("mirror")).toObject();
		withExtra.insert(QStringLiteral("spare"), 1);
		extended.insert(QStringLiteral("mirror"), withExtra);
		TEST_ASSERT(readSymbolJson(extended, read, error));
		TEST_ASSERT(writeSymbolJson(read) == extended);

		// Not an object: refused.
		QJsonObject broken = writeSymbolJson(symbol);
		broken.insert(QStringLiteral("mirror"), 3);
		TEST_ASSERT(!readSymbolJson(broken, read, error));

		// A whole project: symbol mirror and instance text `shown` survive a save and load, byte for byte.
		Fixture f = fixture();
		coilSymbol(f).mirror = SymbolMirror{ QPointF(-3, 1), false, {} };
		InstanceText& text = rootOf(f).instance(f.coil)->texts[QStringLiteral("xref")];
		text.shown = true;
		const QByteArray written = writeProject(f.project);
		TEST_ASSERT(written.contains("\"mirror\": {"));
		TEST_ASSERT(written.contains("\"shown\": true"));
		Project reloaded;
		TEST_ASSERT(readProject(written, reloaded, error));
		const Definition* coil = reloaded.definition(stableId("coil"));
		TEST_ASSERT(coil && coil->symbols.at(QStringLiteral("IEC")).mirror == coilSymbol(f).mirror);
		const Instance* instance = reloaded.definition(f.root) ? reloaded.definition(f.root)->instance(f.coil) : nullptr;
		TEST_ASSERT(instance && instance->texts.count(QStringLiteral("xref")) && instance->texts.at(QStringLiteral("xref")).shown);
		TEST_ASSERT(writeProject(reloaded) == written);
	}

	// Files without the new keys: nothing is added on save (no "mirror", no "shown" of an instance text).
	TEST_FUNCTION(olderFilesKeepTheirBytes)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ContactMirrorTestHelpers;
		using namespace FileTestHelpers;

		const QByteArray expected = withCurrentVersion(golden());
		Project project;
		Diagnostic error;
		TEST_ASSERT(readProject(expected, project, error));
		TEST_ASSERT_M(writeProject(project) == expected, firstDifference(writeProject(project), expected));

		// A hidden and a moved text, as T-116 wrote them.
		Fixture f = fixture();
		coilSymbol(f).mirror.reset();	// the coil as written before T-220 (the library's has `mirror` since T-224)
		rootOf(f).instance(f.coil)->texts[QStringLiteral("xref")].hidden = true;
		rootOf(f).instance(f.no)->texts[QStringLiteral("xref")].offset = QPointF(0, 1.5);
		const QByteArray written = writeProject(f.project);
		TEST_ASSERT(!written.contains("\"mirror\": {"));
		TEST_ASSERT(!written.contains("\"shown\""));
		Project reloaded;
		TEST_ASSERT(readProject(written, reloaded, error));
		TEST_ASSERT(writeProject(reloaded) == written);
	}

	// A symbol's `at` is the top centre of the mirror in the part's frame; no tag push.
	TEST_FUNCTION(layoutUsesAt)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ContactMirrorTestHelpers;

		Fixture plain = fixture();
		coilSymbol(plain).mirror.reset();	// a coil without `at` (the library's has one since T-224)
		const std::optional<InstanceLabel> before = coilMirror(plain);
		TEST_ASSERT(before.has_value());

		Fixture f = fixture();
		coilSymbol(f).mirror = SymbolMirror{ QPointF(-3, 1), true, {} };
		TEST_ASSERT(contactMirrorAnchor(coilSymbol(f)) == QPointF(-3, 1));
		const std::optional<InstanceLabel> placed = coilMirror(f);
		TEST_ASSERT(placed.has_value());
		if (!before || !placed)
			return;
		// The coil sits at (20, 40), not turned.
		TEST_COMPARE_F(placed->box.center().x(), 17.0, 1e-6);
		TEST_COMPARE_F(placed->box.top(), 41.0, 1e-6);
		TEST_COMPARE_F(placed->box.width(), before->box.width(), 1e-6);
		TEST_ASSERT(placed->box.top() != before->box.top() || placed->box.center().x() != before->box.center().x());

		// The instance's offset still moves it from there.
		rootOf(f).instance(f.coil)->texts[QStringLiteral("xref")].offset = QPointF(1, 2);
		const std::optional<InstanceLabel> moved = coilMirror(f);
		TEST_ASSERT(moved && std::abs(moved->box.center().x() - 18.0) < 1e-6 && std::abs(moved->box.top() - 43.0) < 1e-6);

		// Without `at` the anchor is centred 0.4 below the drawing, as before T-220.
		Symbol symbol = coilSymbol(plain);
		const QRectF drawn = symbolDrawingBounds(symbol);
		TEST_ASSERT(contactMirrorAnchor(symbol) == QPointF(drawn.center().x(), drawn.bottom() + 0.4));
	}

	// shown false in the symbol: no mirror on the sheet; the instance's `shown` shows it; `hidden` wins.
	TEST_FUNCTION(hiddenByDefault)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ContactMirrorTestHelpers;
		using namespace CrossReferenceRenderTestHelpers;

		Fixture f = fixture();
		coilSymbol(f).mirror = SymbolMirror{ std::nullopt, false, {} };
		TEST_ASSERT(!contactMirrorShown(f.project, *rootOf(f).instance(f.coil)));
		TEST_ASSERT(!coilMirror(f).has_value());
		const QString svg = svgOf(f, f.sheet1);
		TEST_ASSERT(!svg.contains(QLatin1String("1.5 13-14")));
		TEST_ASSERT(svg.contains(QLatin1String("/1.2")));	// the followers still point to the coil

		rootOf(f).instance(f.coil)->texts[QStringLiteral("xref")].shown = true;
		TEST_ASSERT(contactMirrorShown(f.project, *rootOf(f).instance(f.coil)));
		TEST_ASSERT(coilMirror(f).has_value());
		TEST_ASSERT(svgOf(f, f.sheet1).contains(QLatin1String("1.5 13-14")));

		rootOf(f).instance(f.coil)->texts[QStringLiteral("xref")].hidden = true;
		TEST_ASSERT(!contactMirrorShown(f.project, *rootOf(f).instance(f.coil)));
		TEST_ASSERT(!coilMirror(f).has_value());

		// A symbol without the key shows it.
		Fixture plain = fixture();
		TEST_ASSERT(contactMirrorShown(plain.project, *rootOf(plain).instance(plain.coil)));
	}

	// edit.setInstanceText {shown}: hidden = !shown; `shown` stored only where the symbol hides the mirror by default.
	TEST_FUNCTION(setInstanceTextShown)
	{
		TEST_START;
		using namespace CircuitSimulator;
		using namespace ContactMirrorTestHelpers;
		using namespace SheetContentTestHelpers;

		QTemporaryDir dir;
		TEST_ASSERT(dir.isValid());
		const QString key = QStringLiteral("xref");

		// Shown by default: hiding stores hidden, showing again removes the entry.
		{
			ProjectSession session;
			Fixture f = fixture();
			TEST_ASSERT(openFixture(session, f, dir));
			const auto textOf = [&]() -> const InstanceText* {
				const Instance* instance = currentBlock(session).instance(f.coil);
				return instance && instance->texts.count(key) ? &instance->texts.at(key) : nullptr;
			};
			const int steps = session.undoStack().count();
			TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(f.coil) }, { "key", key }, { "shown", false } }).ok);
			TEST_ASSERT(textOf() && textOf()->hidden && !textOf()->shown);
			TEST_COMPARE(session.undoStack().count(), steps + 1);
			TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(f.coil) }, { "key", key }, { "shown", true } }).ok);
			TEST_ASSERT(textOf() == nullptr);
			TEST_COMPARE(session.undoStack().count(), steps + 2);
		}

		// Hidden by default: showing stores shown; hiding clears it; undo brings it back.
		{
			ProjectSession session;
			Fixture f = fixture();
			coilSymbol(f).mirror = SymbolMirror{ std::nullopt, false, {} };
			TEST_ASSERT(openFixture(session, f, dir));
			const auto textOf = [&]() -> const InstanceText* {
				const Instance* instance = currentBlock(session).instance(f.coil);
				return instance && instance->texts.count(key) ? &instance->texts.at(key) : nullptr;
			};
			const auto shown = [&]() {
				const Instance* instance = currentBlock(session).instance(f.coil);
				return instance && contactMirrorShown(session.context().project, *instance);
			};
			TEST_ASSERT(!shown());
			const int steps = session.undoStack().count();
			TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(f.coil) }, { "key", key }, { "shown", true } }).ok);
			TEST_ASSERT(textOf() && textOf()->shown && !textOf()->hidden);
			TEST_ASSERT(shown());
			TEST_COMPARE(session.undoStack().count(), steps + 1);
			TEST_ASSERT(session.run(QStringLiteral("edit.setInstanceText"), { { "instance", qulonglong(f.coil) }, { "key", key }, { "shown", false } }).ok);
			TEST_ASSERT(textOf() && textOf()->hidden && !textOf()->shown);
			TEST_ASSERT(!shown());
			TEST_ASSERT(session.run(QStringLiteral("edit.undo")).ok);
			TEST_ASSERT(shown());
		}
	}
};

TEST_INSTANTIATE(TST_contactMirror);
