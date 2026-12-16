#include "gui/layout_panel.h"

#include <algorithm>

#include <QAbstractButton>
#include <QButtonGroup>
#include <QCheckBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#include <QVBoxLayout>

#include "gui/page_view.h"
#include "gui/theme.h"

namespace fl::ui {

namespace {

// One way to print a section that comes back: a sketch of three bars (A B A, the A's in the
// accent), a title, one line on what it means for reading, and a round mark when chosen.
class ChoiceCard : public QAbstractButton {
public:
    ChoiceCard(int kind, const QString& title, const QString& text, QWidget* parent)
        : QAbstractButton(parent), kind_(kind), text_(text) {
        setText(title);
        setCheckable(true);
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMinimumWidth(340);
        setFixedHeight(58);
        setAccessibleDescription(text);
    }
    QSize sizeHint() const override { return {370, 58}; }

protected:
    void paintEvent(QPaintEvent*) override {
        const Palette& c = colors();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled()) p.setOpacity(0.45);
        const bool on = isChecked(), hover = underMouse() && isEnabled();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QColor fill = on ? c.accent : c.raisedHover;
        fill.setAlpha(on ? 34 : (hover ? 255 : 0));
        QColor edge = on ? c.accent : (hover ? c.borderHover : c.border);
        if (on) edge.setAlpha(170);
        p.setPen(QPen(edge, 1.0));
        p.setBrush(fill);
        p.drawRoundedRect(r, 7, 7);

        const QRectF sketch(10, (height() - 34) / 2.0, 78, 34);
        p.setPen(Qt::NoPen);
        p.setBrush(c.window);
        p.drawRoundedRect(sketch, 5, 5);
        drawSketch(p, sketch, c);

        // The round mark at the right, like a radio button.
        const QPointF dot(width() - 20.0, height() / 2.0);
        p.setBrush(on ? c.accent : c.window);
        p.setPen(QPen(on ? c.accent : (hover ? c.borderHover : c.borderStrong), 1.2));
        p.drawEllipse(dot, 7, 7);
        if (on) {
            p.setPen(Qt::NoPen);
            p.setBrush(c.onAccent);
            p.drawEllipse(dot, 2.6, 2.6);
        }

        const double tx = sketch.right() + 12, tw = width() - tx - 38;
        p.setPen(on ? c.accent : c.text);
        p.setFont(uiFont(9.0, true));
        p.drawText(QRectF(tx, 8, tw, 18), Qt::AlignLeft | Qt::AlignVCenter, text());
        p.setPen(c.textMuted);
        p.setFont(uiFont(8.0));
        p.drawText(QRectF(tx, 25, tw, height() - 29), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, text_);
    }

private:
    // Three bars of tab: A, B, then A again - printed in full, with a bracket saying "=", or as
    // a short bar with an arrow back to the first.
    void drawSketch(QPainter& p, const QRectF& s, const Palette& c) const {
        const double w = 19, h = 13, gap = 4, top = s.top() + 15.5;
        const double x0 = s.left() + (s.width() - (3 * w + 2 * gap)) / 2.0;
        QColor a = c.accent, b = c.textFaint;
        a.setAlpha(150);
        b.setAlpha(120);
        auto bar = [&](double x, double bw, const QColor& col, bool dashed = false) {
            const QRectF box(x, top, bw, h);
            if (dashed) {
                QPen pen(c.accent, 1.0, Qt::DashLine);
                pen.setDashPattern({2.0, 1.6});
                p.setPen(pen);
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
                return;
            }
            p.setPen(Qt::NoPen);
            p.setBrush(col);
            p.drawRoundedRect(box, 2, 2);
            QColor line = c.window;
            line.setAlpha(150);
            p.setPen(QPen(line, 0.8));
            for (int k = 1; k <= 3; ++k) p.drawLine(QPointF(x + 2, top + k * h / 4), QPointF(x + bw - 2, top + k * h / 4));
        };
        const double x1 = x0 + w + gap, x2 = x1 + w + gap;
        bar(x0, w, a);
        bar(x1, w, b);
        if (kind_ == 2) {
            bar(x2, 8, a, true);
            // An arrow from the short bar back to the first A.
            QPainterPath arc;
            arc.moveTo(x2 + 4, top - 2);
            arc.cubicTo(x2 + 4, s.top() + 4, x0 + w / 2, s.top() + 4, x0 + w / 2, top - 2.5);
            p.setPen(QPen(c.accent, 1.2, Qt::SolidLine, Qt::RoundCap));
            p.setBrush(Qt::NoBrush);
            p.drawPath(arc);
            const QPointF tip(x0 + w / 2, top - 1.5);
            p.drawLine(tip, tip + QPointF(-2.6, -3.2));
            p.drawLine(tip, tip + QPointF(2.6, -3.2));
            return;
        }
        bar(x2, w, a);
        if (kind_ == 1) {
            // The thin bracket over the bars printed again, with its "=".
            p.setPen(QPen(c.accent, 1.1));
            const double y = top - 4;
            p.drawLine(QPointF(x2, y), QPointF(x2 + w, y));
            p.drawLine(QPointF(x2, y), QPointF(x2, y + 2.5));
            p.drawLine(QPointF(x2 + w, y), QPointF(x2 + w, y + 2.5));
            const double ex = x2 + w / 2;
            p.drawLine(QPointF(ex - 3, y - 6), QPointF(ex + 3, y - 6));
            p.drawLine(QPointF(ex - 3, y - 3.5), QPointF(ex + 3, y - 3.5));
        }
    }

    int kind_;
    QString text_;
};

QLabel* heading(const QString& text) {
    auto* l = new QLabel(text);
    l->setObjectName("subsection");
    return l;
}

}  // namespace

QString ReturnChoice::title(int v) {
    switch (v) {
        case 0: return tr("Print it in full");
        case 1: return tr("Print it in full, labelled");
        default: return tr("Point back to it");
    }
}

ReturnChoice::ReturnChoice(QWidget* parent) : QWidget(parent), group_(new QButtonGroup(this)) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(5);
    const QString texts[3] = {
        tr("Printed again each time, just like the first time."),
        tr("Printed again with a small “= bars 9–12” over it, so you see it is the same."),
        tr("One short bar: “play bars 9–12”. The shortest page, but you jump back to read it.")};
    for (int k = 0; k < 3; ++k) {
        auto* card = new ChoiceCard(k, title(k), texts[k], this);
        group_->addButton(card, k);
        v->addWidget(card);
    }
    connect(group_, &QButtonGroup::idClicked, this, &ReturnChoice::changed);
}

int ReturnChoice::value() const { return std::max(0, group_->checkedId()); }

void ReturnChoice::setValue(int v) {
    if (QAbstractButton* b = group_->button(v)) b->setChecked(true);
}

QWidget* ReturnChoice::card(int v) const { return group_->button(v); }

LayoutPanel::LayoutPanel(QWidget* parent) : QWidget(parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(14, 8, 14, 12);
    v->setSpacing(6);

    v->addWidget(heading(tr("COMPACT")));
    compact_ = new QCheckBox(tr("Write what is played again once, with repeat signs"));
    compact_->setToolTip(tr("The same as the Compact button: a passage played again right away goes between |: and :|,\n"
                            "the longest first. Only bars that are exactly alike fold."));
    v->addWidget(compact_);
    auto* later = new QLabel(tr("A section that comes back later in the song:"));
    later->setObjectName("muted");
    v->addSpacing(2);
    v->addWidget(later);
    returns_ = new ReturnChoice;
    v->addWidget(returns_);

    v->addSpacing(6);
    v->addWidget(heading(tr("BARS PER ROW")));
    auto* row = new QHBoxLayout;
    row->setSpacing(0);
    perRow_ = new QButtonGroup(this);
    const int counts[] = {0, 2, 3, 4, 5, 6, 8};
    for (int i = 0; i < 7; ++i) {
        auto* b = new QToolButton;
        b->setObjectName("segment");
        b->setText(counts[i] == 0 ? tr("As many as fit") : QString::number(counts[i]));
        b->setCheckable(true);
        b->setProperty("edge", i == 0 ? "first" : (i == 6 ? "last" : "mid"));
        b->setCursor(Qt::PointingHandCursor);
        perRow_->addButton(b, counts[i]);
        row->addWidget(b);
    }
    row->addStretch(1);
    v->addLayout(row);

    v->addSpacing(6);
    v->addWidget(heading(tr("NOTES")));
    rhythm_ = new QCheckBox(tr("Show rhythm: stems, beams and rests under the tab"));
    v->addWidget(rhythm_);

    v->addSpacing(4);
    auto* line = new QFrame;
    line->setObjectName("hline");
    line->setFixedHeight(1);
    v->addWidget(line);
    auto* foot = new QLabel(tr("The PDF export prints the same layout."));
    foot->setObjectName("muted");
    v->addWidget(foot);

    connect(compact_, &QCheckBox::toggled, this, [this](bool on) {
        returns_->setEnabled(on);
        save();
    });
    connect(returns_, &ReturnChoice::changed, this, &LayoutPanel::save);
    connect(perRow_, &QButtonGroup::idClicked, this, &LayoutPanel::save);
    connect(rhythm_, &QCheckBox::toggled, this, &LayoutPanel::save);
}

void LayoutPanel::sync() {
    syncing_ = true;
    const PageLayoutSettings ls = PageLayoutSettings::load();
    compact_->setChecked(ls.condenseRepeats);
    returns_->setValue(ls.earlierSections);
    returns_->setEnabled(ls.condenseRepeats);
    if (QAbstractButton* b = perRow_->button(ls.barsPerRow)) b->setChecked(true);
    else perRow_->button(0)->setChecked(true);
    rhythm_->setChecked(ls.rhythm);
    syncing_ = false;
}

void LayoutPanel::save() {
    if (syncing_) return;
    PageLayoutSettings l = PageLayoutSettings::load();
    l.condenseRepeats = compact_->isChecked();
    l.earlierSections = returns_->value();
    l.barsPerRow = std::max(0, perRow_->checkedId());
    l.rhythm = rhythm_->isChecked();
    l.save();
    emit changed();
}

}  // namespace fl::ui
