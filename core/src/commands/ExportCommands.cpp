// @file ExportCommands.cpp
// @brief file.exportPdf, file.exportSvg and file.exportPng (T-110), with the report pages (T-112).
#include "ExportCommands.h"
#include "file/SafeWrite.h"
#include "render/PageRenderer.h"
#include "render/ReportPages.h"
#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <optional>

namespace CircuitSimulator
{
	namespace
	{
		using Type = ArgumentInfo::Type;
		using Args = QVariantMap;

		constexpr unsigned kAnyMode = CommandFlag::EditMode | CommandFlag::SimulationMode;
		constexpr double kDefaultDpi = 150;
		constexpr double kMinDpi = 10;
		constexpr double kMaxDpi = 1200;

		enum class Format
		{
			Pdf,
			Svg,
			Png
		};

		CommandResult failure(const Diagnostic& diagnostic)
		{
			CommandResult result;
			result.ok = false;
			result.diagnostics.push_back(diagnostic);
			return result;
		}

		CommandResult badArgument(const QString& command, const QString& argument)
		{
			Diagnostic diagnostic;
			diagnostic.source = Diagnostic::Source::Command;
			diagnostic.code = QStringLiteral("command.badArgument");
			diagnostic.arguments = QStringList{ command, argument };
			return failure(diagnostic);
		}

		bool projectOpen(const CommandContext& context)
		{
			return !context.project.root.isNull();
		}

		QString languageOf(const Args& args)
		{
			const QString language = args.value(QStringLiteral("language")).toString();
			return language.isEmpty() ? QStringLiteral("en") : language;
		}

		// The document's title: the project title, else the root block's name.
		QString documentTitle(const Project& project, const QString& language)
		{
			if (!project.properties.title.trimmed().isEmpty())
				return project.properties.title.trimmed();
			const Definition* root = project.definition(project.root);
			return root ? localized(root->name, language) : QString();
		}

		// The file of page `index` (0-based) of `count`: `path` itself for one page, else <base>-<n>.<ext>.
		QString pageFile(const QString& path, int index, int count)
		{
			if (count == 1)
				return path;
			const QFileInfo info(path);
			const int digits = int(QString::number(count).size());
			const QString name = QStringLiteral("%1-%2.%3").arg(info.completeBaseName()).arg(index + 1, digits, 10, QLatin1Char('0')).arg(info.suffix());
			return info.dir().filePath(name);
		}

		CommandResult exportPages(CommandContext& context, const Args& args, const QString& id, Format format)
		{
			const QString path = args.value(QStringLiteral("file")).toString();
			const QString suffix = QFileInfo(path).suffix().toLower();
			const QString expected = format == Format::Pdf ? QStringLiteral("pdf") : format == Format::Svg ? QStringLiteral("svg") : QStringLiteral("png");
			if (suffix != expected)
				return badArgument(id, QStringLiteral("file"));
			const QString scope = args.value(QStringLiteral("scope"), format == Format::Pdf ? QStringLiteral("all") : QStringLiteral("sheet")).toString();
			if (scope != QLatin1String("all") && scope != QLatin1String("sheet"))
				return badArgument(id, QStringLiteral("scope"));
			const double dpi = args.value(QStringLiteral("dpi"), kDefaultDpi).toDouble();
			if (format == Format::Png && !(dpi >= kMinDpi && dpi <= kMaxDpi))
				return badArgument(id, QStringLiteral("dpi"));

			const Project& project = context.project;
			const QString language = languageOf(args);
			// The report pages (T-112) are part of the document by default in every format: `scope: all` exports them,
			// and the footer of a single sheet counts them, so it matches the PDF.
			const bool reports = args.value(QStringLiteral("reports"), true).toBool();
			const std::vector<DocumentPage> document = documentPages(project, language, reports);
			std::vector<DocumentPage> pages;
			std::vector<int> numbers;	// 1-based page numbers in the document; 0 = none
			int count = int(document.size());
			if (scope == QLatin1String("all"))
			{
				pages = document;
				for (int k = 0; k < count; ++k)
					numbers.push_back(k + 1);
			}
			else
			{
				const DocumentPage page = sheetPage(project, context.block, context.sheet);
				if (page.sheet == 0)
					return badArgument(id, QStringLiteral("scope"));
				pages.push_back(page);
				const auto found = std::find_if(document.begin(), document.end(), [&page](const DocumentPage& other) {
					return other.block == page.block && other.sheet == page.sheet;
				});
				numbers.push_back(found == document.end() ? 0 : int(found - document.begin()) + 1);
				if (found == document.end())
					count = 0;
			}
			if (pages.empty())
				return badArgument(id, QStringLiteral("scope"));

			const QString title = documentTitle(project, language);
			QStringList files;
			Diagnostic error;
			if (format == Format::Pdf)
			{
				// The footers number the pages of the file (one sheet: "Page 1 of 1").
				if (!writeFileBytes(path, renderPdf(project, pages, title, language), error))
					return failure(error);
				files.append(path);
			}
			else
			{
				const int fileCount = int(pages.size());
				for (int k = 0; k < fileCount; ++k)
				{
					const DocumentPage& page = pages[std::size_t(k)];
					const int number = numbers[std::size_t(k)];
					const int total = number > 0 ? count : 0;
					const QString file = pageFile(path, k, fileCount);
					QByteArray bytes;
					if (format == Format::Svg)
					{
						const Definition* block = project.definition(page.block);
						const Sheet* sheet = block ? block->sheet(page.sheet) : nullptr;
						const QString name = page.report ? page.report->name : sheet ? sheet->name : QString();
						bytes = renderPageSvg(project, page, name.isEmpty() || title.isEmpty() ? title + name : title + QStringLiteral(" - ") + name, number, total,
											  language);
					}
					else
					{
						QBuffer buffer(&bytes);
						buffer.open(QIODevice::WriteOnly);
						renderPageImage(project, page, dpi, number, total, language).save(&buffer, "PNG");
					}
					if (!writeFileBytes(file, bytes, error))
						return failure(error);
					files.append(file);
				}
			}
			CommandResult result;
			result.data = QVariantMap{ { QStringLiteral("pages"), int(pages.size()) }, { QStringLiteral("files"), files } };
			return result;
		}

		ArgumentInfo fileArgument(const QString& extension)
		{
			return { QStringLiteral("file"), Type::Text, true, QStringLiteral("path ending in .%1").arg(extension) };
		}

		ArgumentInfo scopeArgument(const QString& defaultScope)
		{
			return { QStringLiteral("scope"), Type::Text, false,
					 QStringLiteral("all (every sheet of the document) or sheet (the shown sheet); default %1").arg(defaultScope) };
		}

		ArgumentInfo reportsArgument()
		{
			return { QStringLiteral("reports"), Type::Bool, false,
					 QStringLiteral("include the BOM and wire list pages after the sheets (exported with scope all, counted in the page footers); default true") };
		}

		ArgumentInfo languageArgument()
		{
			return { QStringLiteral("language"), Type::Text, false, QStringLiteral("language of block names and the title block, e.g. de; default en") };
		}
	}

	void addExportCommands(CommandRegistry& registry)
	{
		registry.add({ QStringLiteral("file.exportPdf"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Writes the sheets as a PDF file at 1:1 on paper, with frame and title block: all sheets of the document, then the BOM and wire list pages, or the shown sheet.")),
					   { fileArgument(QStringLiteral("pdf")), scopeArgument(QStringLiteral("all")), reportsArgument(), languageArgument() },
					   kAnyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Export PDF")), {}, QStringLiteral(":/icons/commands/file.exportPdf.svg") },
					 projectOpen, [](CommandContext& context, const Args& args) { return exportPages(context, args, QStringLiteral("file.exportPdf"), Format::Pdf); });

		registry.add({ QStringLiteral("file.exportSvg"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Writes the shown sheet (or every sheet, one file each) as an SVG drawing on its paper.")),
					   { fileArgument(QStringLiteral("svg")), scopeArgument(QStringLiteral("sheet")), reportsArgument(), languageArgument() },
					   kAnyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Export SVG")), {}, QStringLiteral(":/icons/commands/file.exportSvg.svg") },
					 projectOpen, [](CommandContext& context, const Args& args) { return exportPages(context, args, QStringLiteral("file.exportSvg"), Format::Svg); });

		registry.add({ QStringLiteral("file.exportPng"),
					   QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Writes the shown sheet (or every sheet, one file each) as a PNG image of its paper.")),
					   { fileArgument(QStringLiteral("png")), scopeArgument(QStringLiteral("sheet")),
						 { QStringLiteral("dpi"), Type::Number, false, QStringLiteral("resolution in dots per inch, 10 to 1200; default 150") }, reportsArgument(),
						 languageArgument() },
					   kAnyMode, QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Export PNG")), {}, QStringLiteral(":/icons/commands/file.exportPng.svg") },
					 projectOpen, [](CommandContext& context, const Args& args) { return exportPages(context, args, QStringLiteral("file.exportPng"), Format::Png); });
	}
}
