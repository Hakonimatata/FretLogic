#pragma once
// The sound panel (Mix, Guitar sound, Effects, Reverb) as an overlay from the right edge of
// the window. A short bar at the edge shows it is there. Move the mouse against the window's
// right edge and the sheet slides in over everything; the rest of the window is shaded a
// little but nothing behind moves. When the mouse leaves the sheet it slides out again. Opened from the panel button or View > Sound
// Panel it stays until the mouse has been in it and left, a click on the shade, or Esc.
// Animations follow View > Animations (motion.h).

#include <QFrame>
#include <QPixmap>
#include <QPointer>
#include <functional>

class QScrollArea;
class QTimer;
class QVariantAnimation;

namespace fl::ui {

class SoundOverlay : public QObject {
    Q_OBJECT
public:
    // `content` is the panel (owned by the sheet); `window` is the main window, whose central
    // widget the overlay covers.
    SoundOverlay(QWidget* content, QWidget* window);

    bool isOpen() const { return open_; }
    // fromHover: opened by the mouse at the edge, so leaving closes it at once.
    void setOpen(bool open, bool fromHover = false);
    void toggle() { setOpen(!open_); }

    // For the smoke tests: where the mouse is (global), instead of QCursor::pos().
    void setCursorSource(std::function<QPoint()> f) { cursor_ = std::move(f); }
    QWidget* edgeStrip() const;
    QWidget* sheet() const;
    QWidget* shade() const;
    QVariantAnimation* animation() const { return anim_; }
    double progress() const { return progress_; }  // 0 closed ... 1 open (smoke tests)
    QString slideTiming() const { return timing_; }  // the last slide's set-up (smoke tests)
    void hoverEdge();  // what the edge strip does on hover (smoke tests call it too)
    // Whether a global point is in the hover zone: the window's last few pixels, and when the
    // window touches the screen's right edge also just past it (fractional scaling can put the
    // screen's last pixel one logical pixel outside the window).
    bool inEdgeZone(QPoint global) const;

signals:
    void openChanged(bool open);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    class Shade;
    class Edge;
    void layoutOver();
    void startSlide(bool open);
    void poll();
    void pollEdge();  // while closed: the cursor against the right edge opens the sheet
    QRect sheetRect() const;  // where the sheet sits when open, in window coordinates
    double progress_ = 0.0;   // 0 closed ... 1 open
    QWidget* window_;
    QPointer<QWidget> central_;
    QFrame* sheet_;
    QScrollArea* scroll_;
    Shade* shade_;
    Edge* edge_;
    QVariantAnimation* anim_;
    QTimer* poll_;
    QTimer* dwell_;
    QTimer* edgePoll_;
    int edgeMs_ = 0;       // how long the cursor has rested in the edge zone
    bool edgeRearmed_ = true;  // the cursor has been away from the edge since the sheet closed
    std::function<QPoint()> cursor_;
    bool open_ = false;
    bool armed_ = false;   // the mouse has been in the sheet: leaving it closes the sheet
    int outsideMs_ = 0;    // how long the mouse has been outside the sheet
    QString timing_;
};

}  // namespace fl::ui
