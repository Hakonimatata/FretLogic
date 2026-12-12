#include "gui/theme_dialog.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QConicalGradient>
#include <QDialogButtonBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>
#include <cmath>

#include "gui/theme.h"

namespace fl::ui {

namespace {

QColor withAlpha(QColor c, int a) {
    c.setAlpha(a);
    return c;
}

// A small picture of the window in palette `p`: menu bar, transport bar with a main button and
// the LCD, a tab staff with notes, the playhead and a loop range, the waveform, and the sound
// panel with a knob, a slider and a check box.
void drawMock(QPainter& g, const QRectF& R, const Palette& p) {
    const double x0 = R.left(), y0 = R.top(), w = R.width();
    g.fillRect(R, p.window);
    g.setPen(Qt::NoPen);

    // Menu bar
    const double menuH = 11;
    g.setBrush(p.textMuted);
    for (int i = 0; i < 4; ++i) g.drawRoundedRect(QRectF(x0 + 6 + i * 15, y0 + 4, 10, 3), 1.5, 1.5);
    g.fillRect(QRectF(x0, y0 + menuH - 1, w, 1), p.border);

    // Transport bar: play, the main button, the LCD
    const QRectF bar(x0, y0 + menuH, w, 17);
    g.fillRect(bar, p.panel);
    g.fillRect(QRectF(x0, bar.bottom() - 1, w, 1), p.border);
    const double cy = bar.center().y();
    g.setBrush(p.text);
    g.drawPolygon(QPolygonF({{x0 + 7, cy - 3.5}, {x0 + 7, cy + 3.5}, {x0 + 13, cy}}));
    const QRectF primary(x0 + 19, cy - 5, 30, 10);
    g.setBrush(p.accent);
    g.drawRoundedRect(primary, 3, 3);
    g.setBrush(p.onAccent);
    g.drawRoundedRect(QRectF(primary.left() + 7, cy - 1, 16, 2), 1, 1);
    const QRectF lcd(x0 + 55, cy - 5, 28, 10);
    g.setPen(QPen(p.borderStrong, 1));
    g.setBrush(p.dark ? p.window.darker(125) : p.surface);
    g.drawRoundedRect(lcd, 2, 2);
    g.setPen(Qt::NoPen);
    g.setBrush(p.accent);
    g.drawRoundedRect(QRectF(lcd.left() + 4, cy - 1, 20, 2), 1, 1);

    // Sound panel on the right: a knob, a slider, a check box
    const double sideW = std::round(w * 0.27);
    const QRectF side(R.right() - sideW, bar.bottom(), sideW, R.bottom() - bar.bottom());
    g.fillRect(side, p.panel);
    g.fillRect(QRectF(side.left(), side.top(), 1, side.height()), p.borderStrong);
    const QRectF knob(side.center().x() - 7, side.top() + 8, 14, 14);
    g.setBrush(Qt::NoBrush);
    g.setPen(QPen(p.raised, 2.5, Qt::SolidLine, Qt::RoundCap));
    g.drawArc(knob, 225 * 16, -270 * 16);
    g.setPen(QPen(p.accent, 2.5, Qt::SolidLine, Qt::RoundCap));
    g.drawArc(knob, 225 * 16, -170 * 16);
    g.setPen(Qt::NoPen);
    const double sy = side.top() + 33, sx0 = side.left() + 7, sx1 = side.right() - 7;
    const double sv = sx0 + (sx1 - sx0) * 0.6;
    g.setBrush(p.dark ? p.raised : p.border);
    g.drawRoundedRect(QRectF(sx0, sy - 1.5, sx1 - sx0, 3), 1.5, 1.5);
    g.setBrush(p.accent);
    g.drawRoundedRect(QRectF(sx0, sy - 1.5, sv - sx0, 3), 1.5, 1.5);
    g.setBrush(p.dark ? p.text : p.textMuted);
    g.drawEllipse(QPointF(sv, sy), 3.5, 3.5);
    const QRectF box(sx0, sy + 9, 8, 8);
    g.setBrush(p.accent);
    g.drawRoundedRect(box, 2, 2);
    g.setPen(QPen(p.onAccent, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    g.drawPolyline(QPolygonF({{box.left() + 2, box.center().y()},
                              {box.left() + 3.5, box.bottom() - 2},
                              {box.right() - 1.8, box.top() + 2}}));
    g.setPen(Qt::NoPen);
    g.setBrush(p.textMuted);
    g.drawRoundedRect(QRectF(box.right() + 4, box.center().y() - 1, sx1 - box.right() - 4, 2.5), 1, 1);

    // Editor: loop range, waveform, tab staff, notes, playhead
    const QRectF ed(x0, bar.bottom(), w - sideW, R.bottom() - bar.bottom());
    g.fillRect(ed, p.surface);
    const double left = ed.left() + 6, right = ed.right() - 6;
    const double playX = left + (right - left) * 0.46;
    g.fillRect(QRectF(left + (right - left) * 0.56, ed.top(), (right - left) * 0.24, ed.height()), withAlpha(p.info, 34));
    const double waveH = 16;
    const QRectF wave(ed.left(), ed.bottom() - waveH, ed.width(), waveH);
    g.fillRect(QRectF(ed.left(), wave.top(), ed.width(), 1), p.border);
    for (int i = 0; left + i * 2.0 < right; ++i) {
        const double x = left + i * 2.0;
        const double a = (0.25 + 0.75 * std::abs(std::sin(i * 0.7) * std::sin(i * 0.13 + 0.4))) * (waveH - 6) / 2;
        g.fillRect(QRectF(x, wave.center().y() - a, 1.2, 2 * a), x < playX ? p.waveform : p.waveformDim);
    }
    const double top = ed.top() + 9, gap = 5.4;
    for (int s = 0; s < 6; ++s) g.fillRect(QRectF(left, top + s * gap, right - left, 1), p.staffLine);
    for (double f : {0.0, 0.5, 1.0}) g.fillRect(QRectF(left + (right - left) * f, top, 1, 5 * gap + 1), p.barLine);
    QFont font("Segoe UI");
    font.setPixelSize(7);
    font.setBold(true);
    g.setFont(font);
    enum Kind { Plain, Selected, Edited, Doubtful };
    struct Note {
        double at;
        int string;
        const char* fret;
        Kind kind;
    };
    static constexpr Note kNotes[] = {{0.08, 5, "3", Plain},  {0.17, 3, "0", Plain},    {0.26, 2, "2", Edited},
                                      {0.35, 4, "5", Plain},  {0.44, 1, "3", Selected}, {0.6, 0, "0", Doubtful},
                                      {0.7, 2, "2", Plain},   {0.86, 3, "7", Plain}};
    for (const Note& n : kNotes) {
        const QRectF cell(left + (right - left) * n.at - 3.5, top + n.string * gap - 3.5, 7, 8);
        g.setBrush(n.kind == Selected ? p.accent : p.surface);
        g.drawRoundedRect(cell, 1.5, 1.5);
        g.setPen(n.kind == Selected ? p.onAccent : n.kind == Edited ? p.edited : n.kind == Doubtful ? p.lowConfidence : p.text);
        g.drawText(cell, Qt::AlignCenter, QString::fromLatin1(n.fret));
        g.setPen(Qt::NoPen);
    }
    g.fillRect(QRectF(playX - 0.75, ed.top(), 1.5, ed.height()), p.accent);
    g.setBrush(p.accent);
    g.drawPolygon(QPolygonF({{playX - 3.5, ed.top()}, {playX + 3.5, ed.top()}, {playX, ed.top() + 4}}));
}

}  // namespace

// One theme: the picture of the window in its colours (with the accent chosen for it) and its
// name. The current theme has a ring in its accent.
class ThemeCard : public QAbstractButton {
public:
    ThemeCard(const QString& name, QWidget* parent) : QAbstractButton(parent), name_(name) {
        setObjectName("themeCard:" + name);
        setFixedSize(190, 136);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setAccessibleName(name);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        const Palette& ui = colors();
        const Palette p = themeWithAccent(name_);
        const bool current = ui.name == name_;
        QPainter g(this);
        g.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(3, 3, -3, -3);
        const QRectF shot(r.left(), r.top(), r.width(), r.height() - 24);
        QPainterPath clip;
        clip.addRoundedRect(shot, 7, 7);
        g.save();
        g.setClipPath(clip);
        drawMock(g, shot, p);
        g.restore();
        g.setBrush(Qt::NoBrush);
        if (current) {
            g.setPen(QPen(ui.accent, 2));
            g.drawRoundedRect(shot.adjusted(-1.5, -1.5, 1.5, 1.5), 8.5, 8.5);
        } else {
            g.setPen(QPen(underMouse() ? ui.borderHover : ui.border, 1));
            g.drawRoundedRect(shot.adjusted(-0.5, -0.5, 0.5, 0.5), 7.5, 7.5);
        }
        g.setPen(current ? ui.text : underMouse() ? ui.text : ui.textMuted);
        g.setFont(uiFont(9.0, current));
        g.drawText(QRectF(r.left(), shot.bottom() + 4, r.width(), r.bottom() - shot.bottom() - 4), Qt::AlignCenter, name_);
    }

private:
    QString name_;
};

// One accent colour: a round swatch, ringed when chosen. A small dot under it marks the theme's
// own. The custom swatch is a colour wheel with a "+" (or your colour inside the wheel).
class AccentSwatch : public QAbstractButton {
public:
    AccentSwatch(const QColor& color, bool custom, bool themeDefault, QWidget* parent)
        : QAbstractButton(parent), color_(color), custom_(custom), themeDefault_(themeDefault) {
        setFixedSize(32, 40);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
    }
    void setSelected(bool on) {
        selected_ = on;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        const Palette& ui = colors();
        QPainter g(this);
        g.setRenderHint(QPainter::Antialiasing);
        const QPointF c(16, 16);
        if (selected_ || underMouse()) {
            g.setPen(QPen(selected_ ? ui.text : ui.borderHover, selected_ ? 2 : 1.5));
            g.setBrush(Qt::NoBrush);
            g.drawEllipse(c, 14.5, 14.5);
        }
        g.setPen(Qt::NoPen);
        if (custom_) {
            QConicalGradient wheel(c, 90);
            for (int i = 0; i <= 6; ++i) wheel.setColorAt(i / 6.0, QColor::fromHsvF(static_cast<float>(i % 6) / 6.f, 0.75f, 0.95f));
            g.setBrush(wheel);
            g.drawEllipse(c, 11, 11);
            g.setBrush(color_.isValid() ? color_ : ui.surface);
            g.drawEllipse(c, 7.5, 7.5);
            if (!color_.isValid()) {
                g.setPen(QPen(ui.text, 1.6, Qt::SolidLine, Qt::RoundCap));
                g.drawLine(QPointF(c.x() - 3.5, c.y()), QPointF(c.x() + 3.5, c.y()));
                g.drawLine(QPointF(c.x(), c.y() - 3.5), QPointF(c.x(), c.y() + 3.5));
            }
        } else {
            g.setBrush(color_);
            g.drawEllipse(c, 11, 11);
        }
        if (themeDefault_) {
            g.setPen(Qt::NoPen);
            g.setBrush(ui.textMuted);
            g.drawEllipse(QPointF(16, 36), 2, 2);
        }
    }

private:
    QColor color_;
    bool custom_ = false, themeDefault_ = false, selected_ = false;
};

ThemeDialog::ThemeDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(tr("Theme and accent colour"));
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(18, 16, 18, 14);
    v->setSpacing(8);
    v->setSizeConstraint(QLayout::SetFixedSize);
    auto section = [](const QString& text) {
        auto* l = new QLabel(text.toUpper());
        l->setObjectName("section");
        return l;
    };

    v->addWidget(section(tr("Theme")));
    auto* grid = new QGridLayout;
    grid->setSpacing(8);
    const QStringList names = themeNames();
    for (int i = 0; i < names.size(); ++i) {
        auto* card = new ThemeCard(names[i], this);
        grid->addWidget(card, i / 3, i % 3);
        connect(card, &QAbstractButton::clicked, this, [name = names[i]] {
            if (colors().name != name) setTheme(*qApp, name);
        });
        cards_.push_back(card);
    }
    v->addLayout(grid);

    v->addSpacing(6);
    auto* head = new QHBoxLayout;
    head->addWidget(section(tr("Accent colour")));
    head->addStretch();
    accentName_ = new QLabel;
    accentName_->setObjectName("muted");
    head->addWidget(accentName_);
    v->addLayout(head);
    auto* hint = new QLabel(tr("The highlight colour: playhead, selection, main buttons and everything that is "
                               "switched on. Each theme keeps its own; the dot marks the theme's original."));
    hint->setObjectName("muted");
    hint->setWordWrap(true);
    v->addWidget(hint);
    swatchRow_ = new QHBoxLayout;
    swatchRow_->setSpacing(2);
    v->addLayout(swatchRow_);

    v->addSpacing(6);
    v->addWidget(section(tr("Preview")));
    // Real controls in the app's style sheet: the colours as they will look together.
    auto* preview = new QFrame;
    preview->setObjectName("card");
    auto* row = new QHBoxLayout(preview);
    row->setContentsMargins(12, 10, 12, 10);
    row->setSpacing(12);
    auto* primary = new QPushButton(tr("Analyze"));
    primary->setObjectName("primary");
    auto* plain = new QPushButton(tr("Export"));
    auto* toggle = new QToolButton;
    toggle->setText(tr("Loop"));
    toggle->setCheckable(true);
    toggle->setChecked(true);
    auto* check = new QCheckBox(tr("Snap to grid"));
    check->setChecked(true);
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(0, 100);
    slider->setValue(62);
    slider->setMinimumWidth(120);
    for (QWidget* w : std::initializer_list<QWidget*>{primary, plain, toggle, check, slider}) row->addWidget(w);
    row->addStretch();
    v->addWidget(preview);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
    v->addSpacing(4);
    v->addWidget(buttons);

    connect(&ThemeNotifier::instance(), &ThemeNotifier::changed, this, &ThemeDialog::refresh);
    refresh();
}

void ThemeDialog::refresh() {
    for (ThemeCard* card : cards_) card->update();
    rebuildSwatches();
}

void ThemeDialog::rebuildSwatches() {
    // The swatch that was clicked may be the one being replaced: it goes once its click is done.
    while (QLayoutItem* item = swatchRow_->takeAt(0)) delete item;
    for (AccentSwatch* sw : swatches_) {
        sw->setObjectName({});
        sw->hide();
        sw->deleteLater();
    }
    swatches_.clear();

    const Palette& c = colors();
    const Palette& base = themePalette(c.name);
    bool matched = false;
    for (const AccentChoice& ch : accentChoices(base)) {
        auto* sw = new AccentSwatch(ch.color, false, ch.themeDefault, this);
        sw->setObjectName("accentSwatch:" + ch.name);
        sw->setToolTip(ch.themeDefault ? tr("%1 (%2's own)").arg(ch.name, base.name) : ch.name);
        sw->setAccessibleName(ch.name);
        if (ch.color.rgb() == c.accent.rgb()) {
            matched = true;
            sw->setSelected(true);
            accentName_->setText(ch.themeDefault ? tr("%1 (the theme's own)").arg(ch.name) : ch.name);
        }
        connect(sw, &QAbstractButton::clicked, this, [color = ch.color] {
            if (colors().accent.rgb() != color.rgb()) setAccent(*qApp, color);
        });
        swatchRow_->addWidget(sw);
        swatches_.push_back(sw);
    }
    auto* custom = new AccentSwatch(matched ? QColor() : c.accent, true, false, this);
    custom->setObjectName("accentSwatch:custom");
    custom->setToolTip(tr("Any colour..."));
    custom->setAccessibleName(tr("Custom colour"));
    custom->setSelected(!matched);
    if (!matched) accentName_->setText(tr("Custom %1").arg(c.accent.name()));
    connect(custom, &QAbstractButton::clicked, this, &ThemeDialog::pickCustom);
    swatchRow_->addSpacing(6);
    swatchRow_->addWidget(custom);
    swatchRow_->addStretch();
    swatches_.push_back(custom);
}

void ThemeDialog::pickCustom() {
    const QColor c = QColorDialog::getColor(colors().accent, this, tr("Accent colour"));
    if (c.isValid()) setAccent(*qApp, c);
}

}  // namespace fl::ui
