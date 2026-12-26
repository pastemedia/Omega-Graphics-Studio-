// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/compositor/develop_pipeline.hpp"
#include "omega/foundation/geometry.hpp"
#include "omega/render/render_backend.hpp"

#include <QDialog>
#include <QComboBox>
#include <QPushButton>
#include <QImage>
#include <QLineEdit>
#include <QListWidget>
#include <QString>
#include <QWidget>
#include <functional>
#include <vector>

namespace omega::ui {

class HistogramWidget final : public QWidget {
public:
    explicit HistogramWidget(QWidget* parent = nullptr);

    void set_histogram(const compositor::HistogramData& data);
    [[nodiscard]] const compositor::HistogramData& data() const noexcept { return data_; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    compositor::HistogramData data_{};
};

class NavigatorWidget final : public QWidget {
public:
    explicit NavigatorWidget(QWidget* parent = nullptr);

    std::function<void(DocumentCoord)> on_navigate;
    void mousePressEvent(QMouseEvent* event) override;
    void update_preview(const QImage& surface, const Rect2d& visible_doc,
                        PixelSize doc_size);
    [[nodiscard]] bool has_preview() const noexcept { return !thumbnail_.isNull(); }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QImage thumbnail_;
    Rect2d visible_doc_{};
    PixelSize doc_size_{1, 1};
};

struct StudioCommandEntry {
    QString label{};
    QString category{};
    std::function<void()> action{};
};

class CommandPaletteDialog final : public QDialog {
public:
    CommandPaletteDialog(std::vector<StudioCommandEntry> commands, QWidget* parent = nullptr);

private:
    void apply_filter(const QString& query);
    void execute_selected();
    QComboBox* scope_=nullptr;
    QPushButton* pin_=nullptr;
    QStringList pinned_,recent_;

    std::vector<StudioCommandEntry> commands_;
    std::vector<std::size_t> filtered_indices_;
    QLineEdit* search_edit_ = nullptr;
    QListWidget* list_widget_ = nullptr;
};

} // namespace omega::ui
