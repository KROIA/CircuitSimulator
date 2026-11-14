// @file ReportWriter.cpp
// @brief BOM and wire-list tables, CSV and XLSX writing (T-105).
#include "file/ReportWriter.h"
#include "file/SafeWrite.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUuid>
#include <exception>
#include <string>

#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include <OpenXLSX.hpp>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace CircuitSimulator
{
	namespace
	{
		QString reportText(const char* text)
		{
			return QCoreApplication::translate("CircuitSimulator::Reports", text);
		}

		Diagnostic writeFailed(const QString& path, const QString& reason)
		{
			Diagnostic error;
			error.source = Diagnostic::Source::File;
			error.code = QStringLiteral("file.writeFailed");
			error.arguments = QStringList{ path, reason };
			return error;
		}

		QString csvCell(const QVariant& cell)
		{
			QString text = cell.toString();
			if (!text.contains(QLatin1Char(';')) && !text.contains(QLatin1Char('"')) && !text.contains(QLatin1Char('\r')) && !text.contains(QLatin1Char('\n')))
				return text;
			text.replace(QLatin1Char('"'), QStringLiteral("\"\""));
			return QLatin1Char('"') + text + QLatin1Char('"');
		}

		void appendCsvLine(QByteArray& bytes, const QVariantList& cells)
		{
			QStringList texts;
			for (const QVariant& cell : cells)
				texts.append(csvCell(cell));
			bytes += texts.join(QLatin1Char(';')).toUtf8();
			bytes += "\r\n";
		}
	}

	ReportTable bomTable(const std::vector<BomEntry>& entries)
	{
		ReportTable table;
		table.name = reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "BOM"));
		table.headers = QStringList{ reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Quantity")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Device tags")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Part")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Manufacturer")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Order number")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Description")) };
		for (const BomEntry& entry : entries)
			table.rows.push_back(QVariantList{ entry.quantity, entry.tags.join(QStringLiteral(", ")), entry.part, entry.manufacturer, entry.orderNumber,
											   entry.description });
		return table;
	}

	ReportTable wireListTable(const std::vector<WireListEntry>& entries)
	{
		ReportTable table;
		table.name = reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Wire list"));
		table.headers = QStringList{ reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Block")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "Net")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "From")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "From location")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "To")),
									 reportText(QT_TRANSLATE_NOOP("CircuitSimulator::Reports", "To location")) };
		for (const WireListEntry& entry : entries)
			table.rows.push_back(QVariantList{ entry.block, entry.net, entry.from, entry.fromLocation, entry.to, entry.toLocation });
		return table;
	}

	QByteArray reportCsv(const ReportTable& table)
	{
		QByteArray bytes("\xEF\xBB\xBF");
		QVariantList header;
		for (const QString& title : table.headers)
			header.append(title);
		appendCsvLine(bytes, header);
		for (const QVariantList& row : table.rows)
			appendCsvLine(bytes, row);
		return bytes;
	}

	bool writeReportCsv(const QString& path, const ReportTable& table, Diagnostic& error)
	{
		return writeFileBytes(path, reportCsv(table), error);	// tried again while the old file is held (I-015)
	}

	bool writeReportXlsx(const QString& path, const std::vector<ReportTable>& tables, Diagnostic& error)
	{
		CS_FILE_PROFILING_FUNCTION(CS_COLOR_STAGE_1);
		if (tables.empty())
		{
			error = writeFailed(path, QStringLiteral("no table"));
			return false;
		}
		// Written next to the target under a temporary name, then moved over it: a failed run leaves the old file.
		const QFileInfo target(path);
		const QString temporary = target.absoluteDir().filePath(QStringLiteral(".~report-%1.xlsx").arg(QUuid::createUuid().toString(QUuid::Id128)));
		try
		{
			OpenXLSX::XLDocument document;
			document.create(QDir::toNativeSeparators(temporary).toStdString(), true);
			OpenXLSX::XLWorkbook workbook = document.workbook();
			const std::string firstSheet = workbook.worksheetNames().front();
			for (std::size_t k = 0; k < tables.size(); ++k)
			{
				const ReportTable& table = tables[k];
				const std::string name = table.name.toStdString();
				if (k == 0)
					workbook.worksheet(firstSheet).setName(name);
				else
					workbook.addWorksheet(name);
				OpenXLSX::XLWorksheet sheet = workbook.worksheet(name);
				for (int column = 0; column < table.headers.size(); ++column)
					sheet.cell(1, uint16_t(column + 1)).value() = table.headers.at(column).toStdString();
				for (std::size_t row = 0; row < table.rows.size(); ++row)
					for (int column = 0; column < table.rows[row].size(); ++column)
					{
						const QVariant& value = table.rows[row].at(column);
						OpenXLSX::XLCellAssignable cell = sheet.cell(uint32_t(row + 2), uint16_t(column + 1));
						if (value.typeId() == QMetaType::Int)
							cell.value() = int64_t(value.toInt());
						else
							cell.value() = value.toString().toStdString();
					}
			}
			document.save();
			document.close();
		}
		catch (const std::exception& exception)
		{
			QFile::remove(temporary);
			error = writeFailed(path, QString::fromUtf8(exception.what()));
			return false;
		}
		// The old file may be held for a moment after it was written (I-015): the replace is tried again.
		const bool replaced = retryWrite(
			path,
			[&path, &temporary](Diagnostic& failure) {
				if ((QFile::exists(path) && !QFile::remove(path)) || !QFile::rename(temporary, path))
				{
					failure = writeFailed(path, QStringLiteral("cannot replace the file"));
					return false;
				}
				return true;
			},
			error);
		if (!replaced)
			QFile::remove(temporary);
		return replaced;
	}
}
