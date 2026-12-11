#include "gui/sound_overlay.h"

#include <QApplication>
#include <QCursor>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMainWindow>
#include <QPainter>
#include <QScrollArea>
#include <QScreen>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <algorithm>
#include <cmath>

#include "gui/motion.h"
#include "gui/theme.h"

namespace fl::ui {

namespace {
constexpr double kDim = 0.36;    // how dark the shade gets over the window
constexpr int kShadow = 18;      // px of soft shadow left of the sheet
constexpr int kEdge = 5;         // px of the strip at the window's right edge (the bar, a click)
constexpr int kZone = 6;         // px from the right edge where a resting cursor opens the sheet
constexpr int kBarHeight = 56;   // px of the resting bar that shows the panel is there
constexpr int kDwellMs = 110;    // a short rest, so passing the edge (a scroll bar) does not open it
constexpr int kEdgePollMs = 40;
constexpr int kPollMs = 50;
constexpr int kLeaveMs = 250;    // the mouse may stray this long before the sheet closes
}  // namespace

// The shade over the window. While the sheet slides it paints a picture of the window, the
// dim and a picture of the sheet (cheap frames, nothing behind repaints); when the sheet is
// in, only the dim and the shadow, over the live window. A click on it closes the sheet.
class SoundOverlay::Shade : public QWidget {
public:
    Shade(SoundOverlay* o, QWidget* parent) : QWidget(parent), o_(o) {
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        hide();
    }
    // With the pictures the shade covers everything (opaque: the window behind is not
    // repainted on every frame); without, it is a see-through dim over the live window.
    void setPictures(QPixmap under, QPixmap sheet) {
        under_ = std::move(under);
        sheet_ = std::move(sheet);
        setAttribute(Qt::WA_OpaquePaintEvent, !under_.isNull());
    }
    void clearPictures() {
        under_ = {};
        sheet_ = {};
        setAttribute(Qt::WA_OpaquePaintEvent, false);
        update();
    }
    void setState(double progress, int sheetX) {
        progress_ = progress;
        sheetX_ = sheetX;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        if (!under_.isNull()) p.drawPixmap(0, 0, under_);
        p.fillRect(rect(), QColor(0, 0, 0, static_cast<int>(255 * kDim * progress_)));
        QLinearGradient g(sheetX_ - kShadow, 0, sheetX_, 0);
        g.setColorAt(0, QColor(0, 0, 0, 0));
        g.setColorAt(1, QColor(0, 0, 0, static_cast<int>(110 * std::min(1.0, progress_ * 2))));
        p.fillRect(QRect(sheetX_ - kShadow, 0, kShadow, height()), g);
        if (!sheet_.isNull()) p.drawPixmap(sheetX_, 0, sheet_);
    }
    void mousePressEvent(QMouseEvent*) override { o_->setOpen(false); }
    void wheelEvent(QWheelEvent* e) override { e->accept(); }

private:
    SoundOverlay* o_;
    QPixmap under_, sheet_;
    double progress_ = 0.0;
    int sheetX_ = 0;
};

// The thin strip along the window's right edge: a short bar in the middle shows the panel is
// there; resting the mouse at the edge lights the whole edge and opens the sheet.
class SoundOverlay::Edge : public QWidget {
public:
    Edge(SoundOverlay* o, QWidget* parent) : QWidget(parent), o_(o) {
        setAttribute(Qt::WA_NoSystemBackground);
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setToolTip(tr("Sound panel: mix, guitar sound, effects, reverb"));
    }
    void setHover(bool on) {
        if (on == hover_) return;
        hover_ = on;
        update();
    }
    bool hover() const { return hover_; }

protected:
    void enterEvent(QEnterEvent*) override {
        setHover(true);
        if (QGuiApplication::mouseButtons() == Qt::NoButton) o_->dwell_->start();
    }
    // Leaving does not stop the dwell: at the screen's edge the cursor can be mapped one pixel
    // past the window, and hoverEdge() checks the zone itself.
    void leaveEvent(QEvent*) override { setHover(o_->inEdgeZone(o_->cursor_())); }
    void mousePressEvent(QMouseEvent*) override { o_->setOpen(true, true); }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& c = colors();
        if (hover_) {
            QColor line = c.accent;
            line.setAlpha(150);
            p.fillRect(QRect(width() - 2, 0, 2, height()), line);
        }
        // The resting bar: short and rounded, in the middle of the edge.
        const int h = std::min(kBarHeight, height() / 3);
        const QRectF bar(width() - 4, (height() - h) / 2.0, 3, h);
        p.setPen(Qt::NoPen);
        p.setBrush(hover_ ? c.accent : c.borderHover);
        p.drawRoundedRect(bar, 1.5, 1.5);
    }

private:
    SoundOverlay* o_;
    bool hover_ = false;
};

SoundOverlay::SoundOverlay(QWidget* content, QWidget* window) : QObject(window), window_(window) {
    cursor_ = [] { return QCursor::pos(); };
    shade_ = new Shade(this, window);
    sheet_ = new QFrame(window);
    sheet_->setObjectName("soundSheet");
    sheet_->hide();
    auto* v = new QVBoxLayout(sheet_);
    v->setContentsMargins(1, 0, 0, 0);  // the border line
    scroll_ = new QScrollArea;
    scroll_->setObjectName("dockScroll");
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setWidgetResizable(true);
    content->setObjectName("dockContent");
    scroll_->setWidget(content);
    v->addWidget(scroll_);
    edge_ = new Edge(this, window);

    anim_ = new QVariantAnimation(this);
    anim_->setObjectName("soundSlide");
    connect(anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        progress_ = v.toDouble();
        const QRect r = sheetRect();
        const QRect area = shade_->geometry();
        shade_->setState(progress_, r.x() - area.x() + static_cast<int>(std::lround((1.0 - progress_) * (r.width() + kShadow))));
    });
    connect(anim_, &QVariantAnimation::finished, this, [this] {
        if (open_) {
            sheet_->setGeometry(sheetRect());
            sheet_->raise();
            shade_->clearPictures();
        } else {
            sheet_->hide();
            shade_->hide();
            shade_->clearPictures();
            edge_->show();
            edge_->raise();
        }
    });

    poll_ = new QTimer(this);
    poll_->setInterval(kPollMs);
    connect(poll_, &QTimer::timeout, this, &SoundOverlay::poll);
    dwell_ = new QTimer(this);
    dwell_->setSingleShot(true);
    dwell_->setInterval(kDwellMs);
    connect(dwell_, &QTimer::timeout, this, &SoundOverlay::hoverEdge);
    // The edge strip's enter event misses a cursor flicked into the screen's edge (it can land
    // one logical pixel past the window), so while the sheet is closed and the app is in front
    // the cursor is also checked a few times a second (a cheap position read).
    edgePoll_ = new QTimer(this);
    edgePoll_->setInterval(kEdgePollMs);
    connect(edgePoll_, &QTimer::timeout, this, &SoundOverlay::pollEdge);
    auto followState = [this](Qt::ApplicationState s) {
        if (s == Qt::ApplicationActive && !open_)
            edgePoll_->start();
        else {
            edgePoll_->stop();
            edgeMs_ = 0;
        }
    };
    connect(qApp, &QGuiApplication::applicationStateChanged, this, followState);
    followState(QGuiApplication::applicationState());

    window_->installEventFilter(this);
    if (auto* mw = qobject_cast<QMainWindow*>(window_); mw && mw->centralWidget()) {
        central_ = mw->centralWidget();
        central_->installEventFilter(this);
    }
    layoutOver();
}

QWidget* SoundOverlay::edgeStrip() const { return edge_; }
QWidget* SoundOverlay::sheet() const { return sheet_; }
QWidget* SoundOverlay::shade() const { return shade_; }

QRect SoundOverlay::sheetRect() const {
    const auto* mw = qobject_cast<QMainWindow*>(window_);
    const QRect area = mw && mw->centralWidget() ? mw->centralWidget()->geometry() : window_->rect();
    QWidget* content = scroll_->widget();
    int w = content->sizeHint().width() + 2;
    if (content->sizeHint().height() > area.height()) w += scroll_->verticalScrollBar()->sizeHint().width();
    w = std::min(w, std::max(200, area.width() - 40));
    return {area.right() + 1 - w, area.top(), w, area.height()};
}

void SoundOverlay::layoutOver() {
    const auto* mw = qobject_cast<QMainWindow*>(window_);
    const QRect area = mw && mw->centralWidget() ? mw->centralWidget()->geometry() : window_->rect();
    shade_->setGeometry(area);
    edge_->setGeometry(area.right() + 1 - kEdge, area.top(), kEdge, area.height());
    if (!open_) edge_->raise();
    if (open_ && anim_->state() != QAbstractAnimation::Running) sheet_->setGeometry(sheetRect());
}

void SoundOverlay::hoverEdge() {
    if (open_ || !edgeRearmed_ || QGuiApplication::mouseButtons() != Qt::NoButton ||
        QApplication::activePopupWidget())
        return;
    if (!inEdgeZone(cursor_())) return;
    setOpen(true, true);
}

bool SoundOverlay::inEdgeZone(QPoint global) const {
    if (!window_->isVisible() || window_->isMinimized() || !edge_->isVisible()) return false;
    const QRect strip(edge_->mapToGlobal(QPoint(0, 0)), edge_->size());
    const int right = strip.right();  // the window's last pixel column
    if (global.y() < strip.top() || global.y() > strip.bottom()) return false;
    if (global.x() > right) {
        // Past the window: only when it touches the screen's right edge (maximized or full
        // screen), and only a hair, so resting on a monitor to the right does not open it.
        const QScreen* s = window_->screen();
        return s && s->geometry().right() - right <= 2 && global.x() <= right + 3;
    }
    if (global.x() <= right - kZone) return false;
    // Inside the window: the window itself must be what is under the cursor, not a dialog or
    // another top-level window over it.
    QWidget* under = QApplication::widgetAt(global);
    return under && under->window() == window_;
}

void SoundOverlay::pollEdge() {
    if (open_ || !edge_->isVisible()) return;  // open, or still sliding out
    const bool atEdge = inEdgeZone(cursor_());
    if (!atEdge) edgeRearmed_ = true;
    const bool idle = QGuiApplication::mouseButtons() == Qt::NoButton && !QApplication::activePopupWidget() &&
                      !QApplication::activeModalWidget();
    const bool in = atEdge && idle && edgeRearmed_;
    edge_->setHover(in || edge_->underMouse());
    if (!in) {
        edgeMs_ = 0;
        return;
    }
    edgeMs_ += kEdgePollMs;
    if (edgeMs_ >= kDwellMs) {
        edgeMs_ = 0;
        setOpen(true, true);
    }
}

void SoundOverlay::setOpen(bool open, bool fromHover) {
    if (open == open_) return;
    open_ = open;
    armed_ = fromHover;
    outsideMs_ = 0;
    if (open) {
        poll_->start();
        qApp->installEventFilter(this);
        edge_->hide();
        edge_->setHover(false);
        edgePoll_->stop();
        dwell_->stop();
        edgeMs_ = 0;
    } else {
        poll_->stop();
        qApp->removeEventFilter(this);
        edgeRearmed_ = false;  // closed with the cursor at the edge (Esc): not again at once
        if (QGuiApplication::applicationState() == Qt::ApplicationActive) edgePoll_->start();
    }
    startSlide(open);
    emit openChanged(open);
}

void SoundOverlay::startSlide(bool open) {
    const QRect r = sheetRect();
    const double target = open ? 1.0 : 0.0;
    const int ms = motion::duration(open ? 240 : 200);
    if (anim_->state() == QAbstractAnimation::Running) {
        anim_->stop();  // turn round from where it is (the pictures stay)
    } else {
        // Pictures of what is under the shade and of the sheet, taken once per slide.
        auto* mw = qobject_cast<QMainWindow*>(window_);
        QWidget* centre = mw ? mw->centralWidget() : nullptr;
        if (open) {
            sheet_->setGeometry(r.translated(window_->width() + kShadow, 0));  // laid out, out of sight
            sheet_->show();
            if (sheet_->layout()) sheet_->layout()->activate();
        }
        if (ms > 0) {
            QElapsedTimer t;
            t.start();
            QPixmap under = centre ? centre->grab() : QPixmap();
            const qint64 a = t.nsecsElapsed();
            QPixmap sheetPic = sheet_->grab();
            timing_ = QString("window picture %1 ms, sheet picture %2 ms").arg(a / 1e6, 0, 'f', 1).arg((t.nsecsElapsed() - a) / 1e6, 0, 'f', 1);
            shade_->setPictures(std::move(under), std::move(sheetPic));
            if (!open) sheet_->move(window_->width() + kShadow, r.y());
        }
        shade_->show();
        shade_->raise();
    }
    if (ms <= 0) {
        progress_ = target;
        anim_->setStartValue(target);
        anim_->setEndValue(target);
        shade_->setState(progress_, r.x() - shade_->x());
        emit anim_->finished();
        return;
    }
    // Setting the values of a stopped animation emits valueChanged (with the old end), so
    // take the starting point first.
    const double from = progress_;
    anim_->setDuration(std::max(1, static_cast<int>(std::lround(ms * std::abs(target - from)))));
    anim_->setEasingCurve(open ? QEasingCurve::OutCubic : QEasingCurve::InCubic);
    anim_->setStartValue(from);
    anim_->setEndValue(target);
    anim_->start();
}

void SoundOverlay::poll() {
    if (!open_) return;
    if (QGuiApplication::mouseButtons() != Qt::NoButton || QApplication::activePopupWidget() ||
        QApplication::activeModalWidget()) {
        outsideMs_ = 0;  // a knob drag, a combo box list or a dialog: not leaving
        return;
    }
    const QPoint p = window_->mapFromGlobal(cursor_());
    const bool inside = sheetRect().adjusted(-8, 0, 0, 0).contains(p);
    if (inside) {
        armed_ = true;
        outsideMs_ = 0;
        return;
    }
    if (!armed_) return;
    outsideMs_ += kPollMs;
    if (outsideMs_ >= kLeaveMs) setOpen(false);
}

bool SoundOverlay::eventFilter(QObject* o, QEvent* e) {
    if ((o == window_ || (central_ && o == central_)) &&
        (e->type() == QEvent::Resize || e->type() == QEvent::Move || e->type() == QEvent::Show))
        layoutOver();
    if (open_ && (e->type() == QEvent::ShortcutOverride || e->type() == QEvent::KeyPress)) {
        auto* k = static_cast<QKeyEvent*>(e);
        if (k->key() == Qt::Key_Escape && !QApplication::activePopupWidget()) {
            e->accept();
            if (e->type() == QEvent::KeyPress) setOpen(false);
            return true;
        }
    }
    return QObject::eventFilter(o, e);
}

}  // namespace fl::ui
