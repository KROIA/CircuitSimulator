// @file Clipboard.cpp
// @brief The clipboard actions on QClipboard and the edit.copyImage command.
#include "ui/Clipboard.h"
#include "commands/ProjectSession.h"
#include "file/Fragment.h"
#include "render/HitTest.h"
#include "render/SheetRenderer.h"
#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>

namespace CircuitSimulator
{
	namespace
	{
		constexpr double kImageMargin = 2;	// grid units around the copied content

		CommandResult failure(const QString& code)
		{
			CommandResult result;
			result.ok = false;
			Diagnostic diagnostic;
			diagnostic.source = Diagnostic::Source::Edit;
			diagnostic.code = code;
			result.diagnostics.push_back(diagnostic);
			return result;
		}

		bool clipboardHasFragment()
		{
			const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
			return mime && mime->hasFormat(QString::fromLatin1(kFragmentMimeType));
		}

		CommandResult copyImage(CommandContext& context)
		{
			const Definition* block = context.project.definition(context.block);
			if (!block)
				return failure(QStringLiteral("edit.unknownDefinition"));
			QRectF area = contentBounds(context.project, *block, context.sheet, context.selection);
			if (area.isNull())	// nothing selected on this sheet: all of it
				area = contentBounds(context.project, *block, context.sheet);
			if (area.isNull())
				return failure(QStringLiteral("edit.noElements"));
			area.adjust(-kImageMargin, -kImageMargin, kImageMargin, kImageMargin);
			// While simulating the copy shows the live state of the shown instance, as on screen (D-061 G4; export and
			// print keep the rest position).
			std::shared_ptr<const Frame> frame;
			InstancePath path;
			if (const std::optional<InstancePath> live = livePath(context, context.block, context.instancePath))
			{
				frame = context.runner->frame();
				path = *live;
			}
			const QImage image = renderSheetImage(context.project, *block, context.sheet, area, kCopyImagePixelsPerGrid, false, frame.get(), path);
			QMimeData* mime = new QMimeData;
			mime->setImageData(image);
			mime->setData(QStringLiteral("image/svg+xml"),
						  renderSheetSvg(context.project, *block, context.sheet, area, kCopyImagePixelsPerGrid, false, frame.get(), path));
			QGuiApplication::clipboard()->setMimeData(mime);
			CommandResult result;
			result.data = image;
			return result;
		}
	}

	void setUpClipboard(ActionHub& hub)
	{
		CommandInfo image;
		image.id = QStringLiteral("edit.copyImage");
		image.description = QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Copies the selection (nothing selected: the whole sheet) as an image in the print theme, PNG and SVG."));
		image.flags = CommandFlag::EditMode | CommandFlag::SimulationMode;
		image.title = QStringLiteral(QT_TRANSLATE_NOOP("Commands", "Copy as Image"));
		image.defaultShortcut = QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C);
		image.icon = QStringLiteral(":/icons/commands/edit.copyImage.svg");
		hub.session().registry().add(image, [](const CommandContext& context) { return context.project.definition(context.block) != nullptr; },
									 [](CommandContext& context, const QVariantMap&) { return copyImage(context); });

		const auto toClipboard = [&hub](const QString& id) {
			return [&hub, id](bool) {
				const CommandResult result = hub.run(id);
				if (!result.ok)
					return;
				QMimeData* mime = new QMimeData;
				mime->setData(QString::fromLatin1(kFragmentMimeType), result.data.toString().toUtf8());
				QGuiApplication::clipboard()->setMimeData(mime);
				hub.refresh();	// Paste: the platform may report the change later
			};
		};
		hub.setHandler(QStringLiteral("edit.copy"), toClipboard(QStringLiteral("edit.copy")));
		hub.setHandler(QStringLiteral("edit.cut"), toClipboard(QStringLiteral("edit.cut")));
		hub.setHandler(QStringLiteral("edit.paste"), [&hub](bool) {
			const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
			if (mime && mime->hasFormat(QString::fromLatin1(kFragmentMimeType)))
				hub.run(QStringLiteral("edit.paste"), { { QStringLiteral("fragment"), QString::fromUtf8(mime->data(QString::fromLatin1(kFragmentMimeType))) } });
		});

		const auto hasSelection = [&hub]() { return !hub.session().context().selection.empty(); };
		for (const char* id : { "edit.copy", "edit.cut", "edit.duplicate" })
			hub.setEnabledCondition(QString::fromLatin1(id), hasSelection);
		hub.setEnabledCondition(QStringLiteral("edit.paste"), clipboardHasFragment);
		QObject::connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, &hub, qOverload<>(&ActionHub::refresh));
	}
}
