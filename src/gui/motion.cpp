#include "gui/motion.h"

#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QSettings>
#include <QSplitter>
#include <QVariantAnimation>
#include <QWidget>
#include <cmath>

namespace fl::ui::motion {

namespace {

int& state() {
    static int s = -1;  // -1: not read yet
    return s;
}

// The fading snapshot. It ignores the mouse, so the real widget below works at once.
class FadeOverlay : public QWidget {
public:
    FadeOverlay(QWidget* parent, QPixmap px) : QWidget(parent), px_(std::move(px)) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
    }
    void setOpacity(double o) {
        opacity_ = o;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setOpacity(opacity_);
        p.drawPixmap(rect(), px_);
    }

private:
    QPixmap px_;
    double opacity_ = 1.0;
};

}  // namespace

bool enabled() {
    if (state() < 0) state() = QSettings().value("ui/animations", true).toBool() ? 1 : 0;
    return state() == 1;
}

void setEnabled(bool on) {
    state() = on ? 1 : 0;
    QSettings().setValue("ui/animations", on);
}

int duration(int ms) { return enabled() ? ms : 0; }

void crossfade(QWidget* w, int ms) {
    if (!w || !enabled() || !w->isVisible() || w->width() < 2 || w->height() < 2) return;
    // A top-level window holds its own overlay; anything else is covered by a sibling, so
    // a page switch inside it cannot raise itself above the overlay.
    // (A QSplitter would take a new child in as a column, so a splitter parent passes it to the window.)
    QWidget* host = w->isWindow() ? w : w->parentWidget();
    if (!host) return;
    if (qobject_cast<QSplitter*>(host)) host = w->window();
    auto* overlay = new FadeOverlay(host, w->grab());
    overlay->setGeometry(w->isWindow() ? w->rect() : QRect(w->mapTo(host, QPoint(0, 0)), w->size()));
    overlay->raise();
    overlay->show();
    auto* anim = new QVariantAnimation(overlay);
    anim->setDuration(ms);
    anim->setStartValue(1.0);
    anim->setEndValue(0.0);
    anim->setEasingCurve(QEasingCurve::InOutQuad);
    QObject::connect(anim, &QVariantAnimation::valueChanged, overlay,
                     [overlay](const QVariant& v) { overlay->setOpacity(v.toDouble()); });
    QObject::connect(anim, &QVariantAnimation::finished, overlay, &QObject::deleteLater);
    anim->start();
}

void animateSizes(QSplitter* s, const QList<int>& to, int ms) {
    if (!s) return;
    const QList<int> from = s->sizes();
    // One glide per splitter: a new request replaces a running one.
    auto* old = s->findChild<QVariantAnimation*>("motionSizes", Qt::FindDirectChildrenOnly);
    delete old;
    if (!enabled() || !s->isVisible() || from.size() != to.size()) {
        s->setSizes(to);
        return;
    }
    auto* anim = new QVariantAnimation(s);
    anim->setObjectName("motionSizes");
    anim->setDuration(ms);
    anim->setStartValue(0.0);
    anim->setEndValue(1.0);
    anim->setEasingCurve(QEasingCurve::OutCubic);
    QObject::connect(anim, &QVariantAnimation::valueChanged, s, [s, from, to](const QVariant& v) {
        const double t = v.toDouble();
        QList<int> now;
        for (qsizetype i = 0; i < to.size(); ++i)
            now << static_cast<int>(std::lround(from[i] + (to[i] - from[i]) * t));
        s->setSizes(now);
    });
    QObject::connect(anim, &QVariantAnimation::finished, s, [s, to, anim] {
        s->setSizes(to);
        anim->deleteLater();
    });
    anim->start(QAbstractAnimation::KeepWhenStopped);
}

void reveal(QWidget* w, bool show, int ms) {
    if (!w) return;
    auto* old = w->findChild<QVariantAnimation*>("motionReveal", Qt::FindDirectChildrenOnly);
    delete old;
    if (!enabled() || !w->parentWidget() || !w->parentWidget()->isVisible()) {
        w->setMaximumHeight(QWIDGETSIZE_MAX);
        w->setVisible(show);
        return;
    }
    const int full = w->sizeHint().height();
    const int from = w->isVisible() ? std::min(w->height(), full) : 0;
    const int to = show ? full : 0;
    w->setMaximumHeight(from);
    w->setVisible(true);
    auto* anim = new QVariantAnimation(w);
    anim->setObjectName("motionReveal");
    anim->setDuration(ms);
    anim->setStartValue(from);
    anim->setEndValue(to);
    anim->setEasingCurve(show ? QEasingCurve::OutCubic : QEasingCurve::InCubic);
    QObject::connect(anim, &QVariantAnimation::valueChanged, w, [w](const QVariant& v) { w->setMaximumHeight(v.toInt()); });
    QObject::connect(anim, &QVariantAnimation::finished, w, [w, show, anim] {
        w->setMaximumHeight(QWIDGETSIZE_MAX);
        w->setVisible(show);
        anim->deleteLater();
    });
    anim->start();
}

}  // namespace fl::ui::motion
