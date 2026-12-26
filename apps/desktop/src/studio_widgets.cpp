// SPDX-License-Identifier: GPL-3.0-or-later
#include "studio_widgets.hpp"
#include <QMouseEvent>
#include <QShortcut>
#include <QSettings>

#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>
#include <algorithm>

namespace omega::ui {

HistogramWidget::HistogramWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(210, 108);
    setMaximumHeight(140);
}

void HistogramWidget::set_histogram(const compositor::HistogramData& data) {
    data_ = data;
    update();
}

void HistogramWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(rect(), QColor(20, 23, 28));

    // Subtle quarter grid
    p.setPen(QPen(QColor(52, 58, 70), 1.0));
    const double w = static_cast<double>(width());
    const double h = static_cast<double>(height());
    for (int i = 1; i < 4; ++i) {
        const double gx = w * (static_cast<double>(i) / 4.0);
        p.drawLine(QPointF(gx, 0.0), QPointF(gx, h));
    }

    if (data_.max_count == 0) {
        p.setPen(QColor(130, 138, 154));
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("No histogram data"));
        return;
    }

    const double pad_top = 18.0;
    const double plot_h = std::max(10.0, h - pad_top - 4.0);
    const double inv_max = 1.0 / static_cast<double>(data_.max_count);

    auto draw_channel = [&](const std::array<uint32_t, 256>& bins, QColor fill, QColor stroke) {
        QPainterPath path;
        path.moveTo(0.0, h - 2.0);
        for (std::size_t i = 0; i < 256; ++i) {
            const double x = (static_cast<double>(i) / 255.0) * w;
            const double norm = std::min(1.0, static_cast<double>(bins[i]) * inv_max);
            const double y = (h - 2.0) - norm * plot_h;
            path.lineTo(x, y);
        }
        path.lineTo(w, h - 2.0);
        path.closeSubpath();
        p.fillPath(path, fill);
        p.setPen(QPen(stroke, 1.0));
        p.drawPath(path);
    };

    p.setCompositionMode(QPainter::CompositionMode_Plus);
    draw_channel(data_.r, QColor(220, 60, 60, 85), QColor(248, 113, 113, 170));
    draw_channel(data_.g, QColor(60, 200, 95, 85), QColor(74, 222, 128, 170));
    draw_channel(data_.b, QColor(65, 135, 245, 85), QColor(96, 165, 250, 170));
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    draw_channel(data_.luma, QColor(220, 226, 236, 40), QColor(230, 236, 245, 180));

    // Clipping badges
    const bool shadow_clip = data_.clipped_shadows_pct > 1.0;
    const bool hi_clip = data_.clipped_highlights_pct > 1.0;
    p.fillRect(QRectF(4, 4, 10, 10), shadow_clip ? QColor(56, 189, 248) : QColor(45, 52, 64));
    p.fillRect(QRectF(w - 14, 4, 10, 10), hi_clip ? QColor(248, 113, 113) : QColor(45, 52, 64));
    p.setPen(QColor(175, 184, 200));
    p.drawText(QRectF(18, 1, w - 36, 16), Qt::AlignCenter,
               QString("S:%1%  H:%2%")
                   .arg(data_.clipped_shadows_pct, 0, 'f', 1)
                   .arg(data_.clipped_highlights_pct, 0, 'f', 1));
}

NavigatorWidget::NavigatorWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(210, 130);
    setMaximumHeight(170);
}

void NavigatorWidget::update_preview(const QImage& image, const Rect2d& visible_doc, PixelSize doc_size) {
    visible_doc_=visible_doc;
    doc_size_=doc_size;
    thumbnail_=image;
    update();
}

void NavigatorWidget::mousePressEvent(QMouseEvent* e) {
    if (!on_navigate || thumbnail_.isNull()) return;
    const QRect area((width()-thumbnail_.width())/2,(height()-thumbnail_.height())/2,
                     thumbnail_.width(),thumbnail_.height());
    if(!area.contains(e->position().toPoint())) return;
    const auto pos=e->position()-area.topLeft();
    on_navigate({pos.x()/area.width()*double(doc_size_.width),
                 pos.y()/area.height()*double(doc_size_.height)});
}

void NavigatorWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor(20, 23, 28));
    if (thumbnail_.isNull()) {
        p.setPen(QColor(130, 138, 154));
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("Overview"));
        return;
    }

    const int ox = (width() - thumbnail_.width()) / 2;
    const int oy = (height() - thumbnail_.height()) / 2;
    p.drawImage(ox, oy, thumbnail_);

    const double dw = std::max(1.0, static_cast<double>(doc_size_.width));
    const double dh = std::max(1.0, static_cast<double>(doc_size_.height));
    const double rx = std::clamp(visible_doc_.x / dw, 0.0, 1.0);
    const double ry = std::clamp(visible_doc_.y / dh, 0.0, 1.0);
    const double rw = std::clamp(visible_doc_.right() / dw, rx, 1.0)-rx;
    const double rh = std::clamp(visible_doc_.bottom() / dh, ry, 1.0)-ry;

    const QRectF frame(static_cast<double>(ox) + rx * thumbnail_.width(),
                       static_cast<double>(oy) + ry * thumbnail_.height(),
                       rw * thumbnail_.width(), rh * thumbnail_.height());
    p.setPen(QPen(QColor(56, 189, 248), 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawRect(frame);
}

static QString commandKey(const StudioCommandEntry& entry){
    return entry.category+" / "+entry.label;
}

CommandPaletteDialog::CommandPaletteDialog(std::vector<StudioCommandEntry> commands,
                                           QWidget* parent)
    : QDialog(parent), commands_(std::move(commands)) {
    setWindowTitle(QStringLiteral("Quick Command Palette (Ctrl+K)"));
    resize(610, 440);
    QSettings settings;
    pinned_=settings.value("commands/pins").toStringList();
    recent_=settings.value("commands/recent").toStringList();

    auto* layout = new QVBoxLayout(this);
    search_edit_ = new QLineEdit(this);
    search_edit_->setPlaceholderText(QStringLiteral("Type a tool, persona, preset, or command..."));
    list_widget_ = new QListWidget(this);
    layout->setContentsMargins(16,16,16,13);
    layout->setSpacing(10);
    search_edit_->setClearButtonEnabled(true);
    search_edit_->setMinimumHeight(36);
    search_edit_->setAccessibleName("Search commands and shortcuts");
    search_edit_->setPlaceholderText("Search tools, file actions and shortcuts");
    auto* top=new QHBoxLayout;
    scope_=new QComboBox;
    scope_->setAccessibleName("Filter commands");
    scope_->addItems({"All commands","Pinned","Recent"});
    QStringList groups;
    for(const auto& entry:commands_)if(!groups.contains(entry.category))groups.append(entry.category);
    groups.sort(Qt::CaseInsensitive);
    scope_->addItems(groups);
    scope_->setMinimumHeight(36);
    top->addWidget(scope_);
    top->addWidget(search_edit_,1);
    layout->addLayout(top);
    list_widget_->setAccessibleName("Matching commands");
    list_widget_->setAlternatingRowColors(true);
    list_widget_->setSpacing(1);
    list_widget_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layout->addWidget(list_widget_);
    auto* footer=new QHBoxLayout;
    footer->addWidget(new QLabel("↑ ↓   Navigate      Enter   Run      Esc   Close"));
    footer->addStretch();
    pin_=new QPushButton("Pin");
    pin_->setAutoDefault(false);
    pin_->setShortcut(QKeySequence("Ctrl+D"));
    footer->addWidget(pin_);
    layout->addLayout(footer);
    connect(scope_,&QComboBox::currentIndexChanged,this,[this]{
        apply_filter(search_edit_->text());search_edit_->setFocus();
    });
    connect(list_widget_,&QListWidget::currentRowChanged,this,[this](int row){
        bool valid=row>=0&&size_t(row)<filtered_indices_.size();
        pin_->setEnabled(valid);
        bool pinned=valid&&pinned_.contains(commandKey(commands_[filtered_indices_[size_t(row)]]));
        pin_->setText(pinned?"Unpin   Ctrl+D":"Pin   Ctrl+D");
        pin_->setShortcut(QKeySequence("Ctrl+D"));
    });
    connect(pin_,&QPushButton::clicked,this,[this]{
        const int row=list_widget_->currentRow();
        if(row<0||size_t(row)>=filtered_indices_.size())return;
        const auto index=filtered_indices_[size_t(row)];
        const auto key=commandKey(commands_[index]);
        if(!pinned_.removeAll(key))pinned_.prepend(key);
        QSettings().setValue("commands/pins",pinned_);
        apply_filter(search_edit_->text());
        auto it=std::find(filtered_indices_.begin(),filtered_indices_.end(),index);
        if(it!=filtered_indices_.end())list_widget_->setCurrentRow(int(it-filtered_indices_.begin()));
        search_edit_->setFocus();
    });

    connect(search_edit_, &QLineEdit::textChanged, this,
            [this](const QString& q) { apply_filter(q); });
    connect(search_edit_, &QLineEdit::returnPressed, this, [this] { execute_selected(); });
    connect(list_widget_, &QListWidget::itemActivated, this, [this] { execute_selected(); });

    for(auto key:{Qt::Key_Down,Qt::Key_Up}){
        auto* move=new QShortcut(QKeySequence(key),search_edit_);
        move->setContext(Qt::WidgetShortcut);
        connect(move,&QShortcut::activated,this,[this,key]{
            if(list_widget_->count())list_widget_->setCurrentRow(
                std::clamp(list_widget_->currentRow()+(key==Qt::Key_Down?1:-1),0,list_widget_->count()-1));
        });
    }
    apply_filter(QString{});
    search_edit_->setFocus();
}

void CommandPaletteDialog::apply_filter(const QString& query) {
    list_widget_->clear();
    filtered_indices_.clear();
    const auto term=query.simplified().toCaseFolded();
    const auto words=term.split(' ',Qt::SkipEmptyParts);
    const int scope=scope_->currentIndex();
    struct Hit {size_t index;int rank;bool pinned;};
    std::vector<Hit> matches;
    for(size_t i=0;i<commands_.size();++i){
        const auto& entry=commands_[i];
        const auto key=commandKey(entry);
        const bool pinned=pinned_.contains(key);
        const int recent=int(recent_.indexOf(key));
        if((scope==1&&!pinned)||(scope==2&&recent<0)||(scope>2&&entry.category!=scope_->currentText()))continue;
        const auto full=key.toCaseFolded();
        if(!std::all_of(words.begin(),words.end(),[&](const QString& word){return full.contains(word);}))continue;
        const auto label=entry.label.toCaseFolded();
        int rank=label==term?0:label.startsWith(term)?100:label.contains(term)?200:300;
        rank+=pinned&&scope!=2?0:recent>=0?10+recent:30;
        matches.push_back({i,rank,pinned});
    }
    std::stable_sort(matches.begin(),matches.end(),[](auto a,auto b){return a.rank<b.rank;});
    for(const auto& hit:matches){
        const auto& entry=commands_[hit.index];
        filtered_indices_.push_back(hit.index);
        auto* item=new QListWidgetItem((hit.pinned?"★   ":"")+entry.label+"     ·     "+entry.category,list_widget_);
        item->setToolTip(commandKey(entry));
        item->setSizeHint(QSize(0,std::max(32,list_widget_->fontMetrics().height()+12)));
    }
    if(matches.empty()){
        auto* empty=new QListWidgetItem(scope==1&&term.isEmpty()?"Pin commands with Ctrl+D in All commands.":
            scope==2&&term.isEmpty()?"Commands you run here will appear in Recent.":"No matches. Try another word or category.",list_widget_);
        empty->setFlags(Qt::NoItemFlags);
        pin_->setEnabled(false);
    }else list_widget_->setCurrentRow(0);
}

void CommandPaletteDialog::execute_selected() {
    const int row = list_widget_->currentRow();
    if (row >= 0 && static_cast<std::size_t>(row) < filtered_indices_.size()) {
        const std::size_t idx = filtered_indices_[static_cast<std::size_t>(row)];
        const auto key=commandKey(commands_[idx]);
        recent_.removeAll(key);
        recent_.prepend(key);
        recent_=recent_.mid(0,12);
        QSettings().setValue("commands/recent",recent_);
        const auto cb = commands_[idx].action;
        accept();
        if (cb) cb();
    }
}

} // namespace omega::ui
