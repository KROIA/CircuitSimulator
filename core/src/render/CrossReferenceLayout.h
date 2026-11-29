// @file CrossReferenceLayout.h
// @brief Internal: where the cross-reference texts of a sheet go (T-111, D-045 Q2), shared by the renderer and hit
// testing. Built from the T-107 engine (crossReferences()) and kept per sheet while the engine's result, the symbol
// standard and the tag scheme stay the same, so a frame costs a lookup.
#pragma once

#include "model/CrossReferences.h"
#include "model/Symbol.h"
#include <QLineF>
#include <QRectF>
#include <memory>
#include <unordered_map>
#include <vector>

namespace CircuitSimulator
{
	namespace Painting
	{
		// The key of an instance's text placement (Instance::texts) that moves or hides its cross-reference: the
		// contact mirror of a driver, the "/sheet.column" text of a follower.
		inline const QString& crossReferenceTextKey()
		{
			static const QString key = QStringLiteral("xref");
			return key;
		}

		// One cross-reference text and what it points to.
		struct CrossReferenceText
		{
			enum class Kind
			{
				MirrorRow,		// a row of a driver's contact mirror: points to the contact
				Driver,			// "/1.3" next to a follower: points to the (first) driver
				Partner			// "/2.1" next to a page reference: points to the partner
			};

			Kind kind = Kind::MirrorRow;
			Id source = 0;		// the driver, follower or page reference the text belongs to
			QPointF at;
			TextAnchor anchor = TextAnchor::Left;
			QString text;
			QRectF box;			// uprightTextBox()
			Id target = 0;		// the referenced instance or label
			CrossReferencePlace place;	// where the target sits
		};

		// The contact mirror of one driver: a table of one column per contact kind present (main, NO, NC), each with a
		// contact glyph as its head, a line under the heads and lines between the columns; the rows are texts.
		struct ContactMirrorLook
		{
			Id driver = 0;
			QRectF bounds;
			std::vector<QLineF> lines;
			std::vector<std::pair<QRectF, CrossReferenceContact::Kind>> glyphs;
		};

		struct CrossReferenceLayout
		{
			std::vector<ContactMirrorLook> mirrors;
			std::vector<CrossReferenceText> texts;
			// The designation (deviceDesignation(): aspects and prefix sign) of every instance of the sheet bound to a
			// device with a tag or aspects.
			std::unordered_map<Id, QString> designations;
		};

		// Size of the cross-reference texts (the terminal designations' size).
		constexpr double kCrossReferenceTextSize = 9.0 / 20.0;

		// The layout of `sheet` of `block`. Mirrors and "/1.3" texts are placed from drawingBounds() in `standard`, moved
		// by the instance text `xref` (its offset in the part's frame, T-134). A contact with its tag on the left
		// (tagLeftOfContact(), T-216) has its "/1.3" under the tag's default place instead.
		std::shared_ptr<const CrossReferenceLayout> crossReferenceLayout(const Project& project, const Definition& block, Id sheet,
																		 const QString& standard);
	}
}
