// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/compositor/compositor.hpp"
#include "omega/document/document.hpp"
#include "omega/render/qpainter_backend.hpp"
#include "omega/typography/text_shaper.hpp"

#include <QApplication>
#include <QImage>
#include <QMainWindow>
#include <QPainter>
#include <QWidget>

class CanvasViewportWidget final : public QWidget {
public:
    CanvasViewportWidget(omega::doc::Document& doc, QWidget* parent = nullptr)
        : QWidget(parent), doc_(doc) {
        setMinimumSize(640, 480);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        omega::render::RenderSurface surface(width(), height());
        omega::render::QPainterRenderBackend backend;
        omega::compositor::TiledCompositor comp;
        omega::render::ViewportRenderRequest req;
        req.visible_doc_rect = {0.0, 0.0, static_cast<double>(width()),
                                static_cast<double>(height())};
        if (comp.render(doc_, req, backend, surface, shaper_)) {
            QImage img(surface.rgba8.data(), surface.width, surface.height, surface.width * 4,
                       QImage::Format_RGBA8888_Premultiplied);
            QPainter p(this);
            p.drawImage(0, 0, img);
        }
    }

private:
    omega::doc::Document& doc_;
    omega::typo::TextShaper shaper_;
};

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    omega::doc::Document doc;
    doc.title = "Omega Graphics Studio";
    doc.pixel_dimensions = {800, 600};

    QMainWindow win;
    win.setWindowTitle("Omega Graphics Studio (Phase 0 Shell)");
    win.setCentralWidget(new CanvasViewportWidget(doc, &win));
    win.resize(960, 640);
    win.show();
    return app.exec();
}
