#pragma once
// The main window's three columns: left panel | editor | right panel. Instead of dock
// widgets (move, float, close) the side panels are fixed columns: drag a handle to change
// a panel's width, click the arrow on the handle (or View > Left/Right Panel) to slide the
// panel in or out. Widths and collapsed states are kept between sessions.

#include <QPixmap>
#include <QPointer>
#include <QSplitter>
#include <QSplitterHandle>

class QScrollArea;
class QVariantAnimation;

namespace fl::ui {

// The picture that slides while a panel moves in or out: what lies under the panel, with
// the panel's picture moved sideways by `progress` (0 in place ... 1 out of view).
class SlideOverlay : public QWidget {
public:
    SlideOverlay(QWidget* parent, QPixmap under, QPixmap panel, int direction);
    void setProgress(double p);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QPixmap under_, panel_;
    int direction_;  // -1 slides out to the left, +1 to the right
    double progress_ = 0.0;
};

class ColumnSplitter : public QSplitter {
    Q_OBJECT
public:
    enum Side { Left = 0, Right = 1 };
    // left and right are scroll areas (the panels); their width never goes below what
    // their content needs (no sideways scrolling), except while sliding in or out.
    ColumnSplitter(QScrollArea* left, QWidget* centre, QScrollArea* right, QWidget* parent = nullptr);

    bool isCollapsed(Side s) const { return collapsed_[s]; }
    void setCollapsed(Side s, bool collapsed, bool animate = true);
    void toggle(Side s) { setCollapsed(s, !collapsed_[s]); }
    void restoreSettings();  // after the window has its size
    void saveSettings() const;
    QString slideTiming() const { return slideTiming_; }  // the last slide's set-up cost (smoke test)

signals:
    void collapsedChanged(int side, bool collapsed);

protected:
    QSplitterHandle* createHandle() override;
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    QScrollArea* panel(Side s) const { return s == Left ? left_ : right_; }
    void updateMinimum(Side s);
    void onMoved();
    QScrollArea* left_;
    QScrollArea* right_;
    bool collapsed_[2] = {false, false};
    int width_[2] = {300, 320};    // width when shown
    int needed_[2] = {270, 280};   // what the content needs
    bool animating_ = false;
    int handlesMade_ = 0;
    QVariantAnimation* anim_ = nullptr;
    QPointer<SlideOverlay> slide_;
    QString slideTiming_;
    unsigned slideGen_ = 0;
};

// A splitter handle with an arrow button in its middle: drag the handle to resize, click
// the arrow to slide the neighbouring panel in or out.
class ColumnHandle : public QSplitterHandle {
    Q_OBJECT
public:
    ColumnHandle(ColumnSplitter::Side side, ColumnSplitter* parent);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    QRect buttonRect() const;
    ColumnSplitter::Side side_;
    bool hover_ = false, hoverButton_ = false, pressedButton_ = false;
};

}  // namespace fl::ui
