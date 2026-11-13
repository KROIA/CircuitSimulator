// @file AppearanceEditor.h
// @brief The block appearance editor (06-ui-layout section 4, T-077): a centre tab where a block's symbol is laid out
// (pins along the sides, the body size), titled and described, and given an image, with a live preview.
#pragma once

#include "CircuitSimulator_base.h"
#include "model/Definition.h"
#include "render/Theme.h"
#include <QImage>
#include <QPointer>
#include <QWidget>
#include <functional>
#include <optional>

class QLabel;
class QLineEdit;
class QPushButton;

namespace CircuitSimulator
{
	class ActionHub;
	class AppearanceCanvas;

	// Edits the appearance of one block definition (01 BlockAppearance) through block.setAppearance and block.setImage,
	// run through the action hub (a refusal goes to the Messages panel), one undo step per gesture:
	//   - the canvas "<name>.canvas" draws the block's symbol as placed blocks show it (T-067: body, pins with their
	//     names, title, image) on the grid. Dragging a pin moves it along the sides (the nearest side, whole grid
	//     offsets, not on a corner); dragging the right edge, the bottom edge or the bottom-right corner resizes the
	//     body (at least kMinSide grid per side). The release runs one block.setAppearance (pins or size); a drag that
	//     ends where it started runs nothing.
	//   - the fields "<name>.title" and "<name>.description" (English texts, as the command takes them) run
	//     block.setAppearance {title} or {description} when edited and committed (Enter or leaving the field);
	//   - "<name>.importImage" asks for an image file (the image prompt, default a file dialog) and runs block.setImage;
	//     "<name>.removeImage" (enabled with an image) runs block.setAppearance {image: ""};
	//   - "<name>.preview" shows the symbol as the Library panel's thumbnail shows it (renderThumbnail).
	// <name> is the object name "appearanceEditor.<definition id without braces>". The editor follows the session
	// (documentChanged: undo and redo included); while simulating it is disabled. When the definition is gone (deleted,
	// another project) it emits definitionGone and shows nothing.
	class CIRCUIT_SIMULATOR_API AppearanceEditor : public QWidget
	{
		Q_OBJECT
	public:
		static constexpr int kMinSide = 2;			// grid units
		static constexpr int kPreviewPixels = 160;

		AppearanceEditor(ActionHub& hub, const QUuid& definition, QWidget* parent = nullptr);
		~AppearanceEditor() override;

		QUuid definition() const { return m_definition; }
		// The definition in the session's project; null when it is gone or not a block.
		const Definition* block() const;
		void setTheme(Theme::Kind theme);
		Theme::Kind theme() const { return m_theme; }

		// Where Import asks for the image file; returns the path, empty to cancel.
		using ImagePrompt = std::function<QString()>;
		void setImagePrompt(ImagePrompt prompt) { m_imagePrompt = std::move(prompt); }
		// Runs block.setImage with `file`; false when it failed (reported through the hub).
		bool importImage(const QString& file);
		// Runs block.setAppearance {image: ""}; false when it failed or there is no image.
		bool removeImage();
		// Reads the definition again (normally on documentChanged).
		void refresh();

		// Test hooks: the canvas, the canvas position of a port's outer pin and of a grid point (symbol coordinates, as
		// drawn now), and the preview image.
		QWidget& canvas() const;
		std::optional<QPointF> pinPosition(Id port) const;
		QPointF canvasPosition(const QPointF& grid) const;
		QImage previewImage() const { return m_preview; }

	signals:
		void definitionGone();

	private:
		friend class AppearanceCanvas;
		void commitText(QLineEdit* field, const QString& argument);
		void askImage();
		bool runAppearance(const QVariantMap& arguments);

		ActionHub& m_hub;
		QUuid m_definition;
		Theme::Kind m_theme = Theme::Kind::Dark;
		AppearanceCanvas* m_canvas = nullptr;
		QLineEdit* m_title = nullptr;
		QLineEdit* m_description = nullptr;
		QPushButton* m_import = nullptr;
		QPushButton* m_remove = nullptr;
		QLabel* m_previewLabel = nullptr;
		QImage m_preview;
		ImagePrompt m_imagePrompt;
		bool m_gone = false;
	};
}
