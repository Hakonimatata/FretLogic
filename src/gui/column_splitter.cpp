#include "gui/column_splitter.h"

#include <QCoreApplication>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QTimer>
#include <QVariantAnimation>
#include <algorithm>

#include "gui/motion.h"
#include "gui/theme.h"

namespace fl::ui {

namespace {
constexpr int kHandle = 9;      // handle width (px)
constexpr int kMinCentre = 320;  // the editor never gets narrower than this when a panel opens
}  // namespace

ColumnSplitter::ColumnSplitter(QScrollArea* left, QWidget* centre, QScrollArea* right, QWidget* parent)
    : QSplitter(Qt::Horizontal, parent), left_(left), right_(right) {
    setHandleWidth(kHandle);
    setChildrenCollapsible(true);
    addWidget(left);
    addWidget(centre);
    addWidget(right);
    setCollapsible(0, true);
    setCollapsible(1, false);
    setCollapsible(2, true);
    setStretchFactor(0, 0);
    setStretchFactor(1, 1);
    setStretchFactor(2, 0);
    for (Side s : {Left, Right}) {
        panel(s)->widget()->installEventFilter(this);
        updateMinimum(s);
    }
    connect(this, &QSplitter::splitterMoved, this, &ColumnSplitter::onMoved);
}

QSplitterHandle* ColumnSplitter::createHandle() {
    // Handle 0 sits before the first widget and is never shown; 1 is the left panel's, 2 the right's.
    const int index = handlesMade_++;
    return new ColumnHandle(index <= 1 ? Left : Right, this);
}

bool ColumnSplitter::eventFilter(QObject* o, QEvent* e) {
    if (e->type() == QEvent::LayoutRequest) {
        for (Side s : {Left, Right})
            if (o == panel(s)->widget()) updateMinimum(s);
    }
    return QSplitter::eventFilter(o, e);
}

void ColumnSplitter::updateMinimum(Side s) {
    QScrollArea* a = panel(s);
    const int need = a->widget()->minimumSizeHint().width() + a->verticalScrollBar()->sizeHint().width() + 2;
    needed_[s] = std::max(s == Left ? 270 : 280, need);
    a->setMinimumWidth(animating_ || collapsed_[s] ? 0 : needed_[s]);
}

void ColumnSplitter::onMoved() {
    if (animating_) return;
    const QList<int> sz = sizes();
    for (Side s : {Left, Right}) {
        const int w = sz.value(s == Left ? 0 : 2);
        const bool nowCollapsed = w <= 0;
        if (!nowCollapsed) width_[s] = w;
        if (nowCollapsed != collapsed_[s]) {  // dragged shut, or dragged open again
            collapsed_[s] = nowCollapsed;
            updateMinimum(s);
            emit collapsedChanged(s, nowCollapsed);
        }
    }
}

void ColumnSplitter::setCollapsed(Side s, bool collapsed, bool animate) {
    if (collapsed_[s] == collapsed) return;
    const int idx = s == Left ? 0 : 2;
    const QList<int> from = sizes();
    if (from.size() != 3) return;
    const int total = from[0] + from[1] + from[2];
    if (collapsed && from[idx] > 0) width_[s] = from[idx];
    QList<int> to = from;
    to[idx] = collapsed ? 0 : std::max(width_[s], needed_[s]);
    to[1] = total - to[0] - to[2];
    if (to[1] < kMinCentre) {  // opening a panel in a narrow window: take room from the other panel first
        const int other = idx == 0 ? 2 : 0;
        const int give = std::min(to[other], kMinCentre - to[1]);
        if (!collapsed_[other == 0 ? Left : Right]) to[other] = std::max(0, to[other] - give);
        to[1] = total - to[0] - to[2];
    }
    collapsed_[s] = collapsed;
    if (anim_) anim_->stop();
    delete slide_;  // a slide still running is cut short: the new one starts from the real layout
    left_->setMinimumWidth(0);
    right_->setMinimumWidth(0);
    auto finish = [this, s, collapsed] {
        animating_ = false;
        delete slide_;
        updateMinimum(Left);
        updateMinimum(Right);
        emit collapsedChanged(s, collapsed);
    };
    if (!animate || !isVisible() || !motion::enabled()) {
        setSizes(to);
        finish();
        return;
    }
    // The slide moves a picture, not the layout: the editor in the middle is resized once,
    // and every frame only draws two images (resizing the editor on every frame managed about
    // 20 frames a second). The picture of the panel slides over a picture of what lies under it.
    animating_ = true;
    // The panel and its handle: [panel | handle] on the left, [handle | panel] on the right.
    auto region = [this, s] {
        const QRect h = handle(s == Left ? 1 : 2)->geometry();
        return s == Left ? QRect(0, 0, h.right() + 1, height()) : QRect(h.left(), 0, width() - h.left(), height());
    };
    // Let the editor finish adapting to its new width (layouts, a repaint) before it is
    // pictured; user input waits.
    auto settle = [] { QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents); };
    QElapsedTimer clock;
    clock.start();
    QPixmap panelPx, under;
    QRect area;
    if (collapsed) {
        area = region();
        panelPx = grab(area);
        setSizes(to);
        settle();
        under = grab(area);  // the editor, already at its new width
    } else {
        // Where the panel and its handle will be, pictured as it is now.
        const int w = to[s == Left ? 0 : 2] + kHandle;
        under = grab(s == Left ? QRect(0, 0, w, height()) : QRect(width() - w, 0, w, height()));
        setSizes(to);
        settle();
        area = region();
        panelPx = grab(area);
    }
    // On the window, not on the splitter: a QSplitter takes every new child widget in as a column.
    QWidget* host = window();
    slide_ = new SlideOverlay(host, under, panelPx, s == Left ? -1 : 1);
    slide_->setGeometry(area.translated(mapTo(host, QPoint(0, 0))));
    slide_->setProgress(collapsed ? 0.0 : 1.0);
    slide_->raise();
    slide_->show();
    const qint64 prepMs = clock.elapsed();
    // Paint the editor at its new width now, before the clock starts: that one expensive paint
    // would otherwise eat the first frames of the slide.
    widget(1)->repaint();
    slide_->repaint();
    slideTiming_ = QString("prepare %1 ms, editor paint %2 ms").arg(prepMs).arg(clock.elapsed() - prepMs);
    if (!anim_) {
        anim_ = new QVariantAnimation(this);
        anim_->setObjectName("columnSlide");
        anim_->setEasingCurve(QEasingCurve::OutCubic);
    }
    anim_->setDuration(collapsed ? 190 : 230);
    anim_->disconnect(this);
    anim_->setStartValue(collapsed ? 0.0 : 1.0);  // 0 = in place, 1 = slid out of view
    anim_->setEndValue(collapsed ? 1.0 : 0.0);
    connect(anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        if (slide_) slide_->setProgress(v.toDouble());
    });
    connect(anim_, &QVariantAnimation::finished, this, finish);
    // Start on the next turn of the event loop, once the resize's other events are handled:
    // the clock then runs from the first frame you see.
    const unsigned gen = ++slideGen_;
    QTimer::singleShot(0, this, [this, gen] {
        if (gen == slideGen_ && anim_) anim_->start();
    });
}

// ------------------------------------------------------------------ slide picture

SlideOverlay::SlideOverlay(QWidget* parent, QPixmap under, QPixmap panel, int direction)
    : QWidget(parent), under_(std::move(under)), panel_(std::move(panel)), direction_(direction) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_OpaquePaintEvent);  // covers its area: nothing below is repainted per frame
}

void SlideOverlay::setProgress(double p) {
    progress_ = p;
    repaint();  // now, in step with the animation clock
}

void SlideOverlay::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.drawPixmap(0, 0, under_);
    const double dx = direction_ * progress_ * width();
    p.drawPixmap(QPointF(dx, 0), panel_);
}

void ColumnSplitter::restoreSettings() {
    QSettings st;
    width_[Left] = std::max(needed_[Left], st.value("layout/leftWidth", 300).toInt());
    width_[Right] = std::max(needed_[Right], st.value("layout/rightWidth", 320).toInt());
    collapsed_[Left] = st.value("layout/leftCollapsed", false).toBool();
    collapsed_[Right] = st.value("layout/rightCollapsed", false).toBool();
    const int total = std::max(width(), 800) - 2 * kHandle;
    const int l = collapsed_[Left] ? 0 : width_[Left], r = collapsed_[Right] ? 0 : width_[Right];
    updateMinimum(Left);
    updateMinimum(Right);
    setSizes({l, std::max(kMinCentre, total - l - r), r});
    emit collapsedChanged(Left, collapsed_[Left]);
    emit collapsedChanged(Right, collapsed_[Right]);
}

void ColumnSplitter::saveSettings() const {
    QSettings st;
    const QList<int> sz = sizes();
    st.setValue("layout/leftWidth", collapsed_[Left] || sz.value(0) <= 0 ? width_[Left] : sz.value(0));
    st.setValue("layout/rightWidth", collapsed_[Right] || sz.value(2) <= 0 ? width_[Right] : sz.value(2));
    st.setValue("layout/leftCollapsed", collapsed_[Left]);
    st.setValue("layout/rightCollapsed", collapsed_[Right]);
}

// ------------------------------------------------------------------ handle

ColumnHandle::ColumnHandle(ColumnSplitter::Side side, ColumnSplitter* parent)
    : QSplitterHandle(Qt::Horizontal, parent), side_(side) {
    setMouseTracking(true);
    setAttribute(Qt::WA_Hover);
}

QSize ColumnHandle::sizeHint() const { return {kHandle, QSplitterHandle::sizeHint().height()}; }

QRect ColumnHandle::buttonRect() const { return QRect(0, height() / 2 - 26, width(), 52); }

void ColumnHandle::paintEvent(QPaintEvent*) {
    const Palette& pal = colors();
    QPainter p(this);
    p.fillRect(rect(), pal.window);
    QColor line = hover_ && !hoverButton_ ? pal.accent : pal.border;
    p.fillRect(QRect(width() / 2, 0, 1, height()), line);
    // The arrow button: points the way the panel will move.
    const QRect b = buttonRect().adjusted(1, 0, -1, 0);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(hoverButton_ ? pal.accent : pal.raised);
    p.drawRoundedRect(b, 3, 3);
    auto* split = static_cast<ColumnSplitter*>(splitter());
    const bool collapsed = split->isCollapsed(side_);
    // Left panel: shown -> "<" (slide it away), hidden -> ">". The right panel mirrors it.
    const bool pointLeft = (side_ == ColumnSplitter::Left) != collapsed;
    const double cx = b.center().x() + 0.5, cy = b.center().y() + 0.5;
    const double dx = pointLeft ? 1.6 : -1.6;
    p.setPen(QPen(hoverButton_ ? pal.onAccent : pal.textMuted, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(QPolygonF({{cx + dx, cy - 3.5}, {cx - dx, cy}, {cx + dx, cy + 3.5}}));
}

void ColumnHandle::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton && buttonRect().contains(e->position().toPoint())) {
        // On press, not release: the panel starts moving the moment you click.
        pressedButton_ = true;
        static_cast<ColumnSplitter*>(splitter())->toggle(side_);
        update();
        e->accept();
        return;
    }
    QSplitterHandle::mousePressEvent(e);
}

void ColumnHandle::mouseMoveEvent(QMouseEvent* e) {
    const bool over = buttonRect().contains(e->position().toPoint());
    if (over != hoverButton_) {
        hoverButton_ = over;
        setCursor(over ? Qt::PointingHandCursor : Qt::SplitHCursor);
        setToolTip(over ? tr("Show or hide the panel") : tr("Drag to change the panel's width"));
        update();
    }
    if (pressedButton_) return;
    QSplitterHandle::mouseMoveEvent(e);
}

void ColumnHandle::mouseReleaseEvent(QMouseEvent* e) {
    if (pressedButton_) {
        pressedButton_ = false;
        // toggled on press
        update();
        return;
    }
    QSplitterHandle::mouseReleaseEvent(e);
}

void ColumnHandle::enterEvent(QEnterEvent*) {
    hover_ = true;
    update();
}

void ColumnHandle::leaveEvent(QEvent*) {
    hover_ = hoverButton_ = false;
    update();
}

}  // namespace fl::ui
