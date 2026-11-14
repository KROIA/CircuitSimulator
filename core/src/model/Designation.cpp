// @file Designation.cpp
// @brief deviceDesignation (T-095), the IEC 81346-2 tag scheme (T-102).
#include "model/Designation.h"
#include <QRegularExpression>

namespace CircuitSimulator
{
	QString deviceDesignation(const Project& project, const QUuid& block, Id sheet, Id device)
	{
		const Definition* definition = project.definition(block);
		const Device* found = definition ? definition->device(device) : nullptr;
		if (!found)
			return {};
		const Sheet* shown = sheet != 0 ? definition->sheet(sheet) : nullptr;
		const QString sheetFunction = shown ? shown->function : QString();
		const QString sheetLocation = shown ? shown->location : QString();
		const TagScheme& scheme = project.settings.tags;

		// The text shown for one aspect; empty for none.
		const auto aspect = [&scheme](const QString& own, const QString& ofSheet) {
			switch (scheme.aspects)
			{
				case TagAspects::Auto:
					return own != ofSheet ? own : QString();
				case TagAspects::Always:
					return own.isEmpty() ? ofSheet : own;
				case TagAspects::Never:
					break;
			}
			return QString();
		};
		const QString function = aspect(found->function, sheetFunction);
		const QString location = aspect(found->location, sheetLocation);

		QString text;
		if (!function.isEmpty())
			text += QLatin1Char('=') + function;
		if (!location.isEmpty())
			text += QLatin1Char('+') + location;
		if (!found->tag.isEmpty())
			text += (scheme.prefixSign || !text.isEmpty() ? QStringLiteral("-") : QString()) + found->tag;
		return text;
	}

	bool isSchemeTag(const QString& tag)
	{
		static const QRegularExpression scheme(QStringLiteral("^[A-HJ-NP-Z]{1,3}[0-9]+$"));
		return scheme.match(tag).hasMatch();
	}

	QString tagLetters(const QString& tag)
	{
		qsizetype letters = 0;
		while (letters < tag.size() && tag[letters].isLetter())
			++letters;
		return tag.left(letters);
	}
}
