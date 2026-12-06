#pragma once
// A rotary knob as in audio plug-ins: a 270-degree arc with the value lit in the accent
// colour (from the middle for a bipolar knob), the name and the value under it.
//
// Drag up or right to turn it up (the pointer is hidden and stays put, so a drag is never
// stopped by the screen edge), Shift for fine steps. Double-click or Ctrl+click resets to
// the default. Arrow keys, Page Up/Down, Home/End; the mouse wheel once the knob has focus
// (the wheel guard: scrolling a panel never turns a knob by accident).

#include <QWidget>
#include <functional>

class QVariantAnimation;

namespace fl::ui {

class Knob : public QWidget {
    Q_OBJECT
public:
    Knob(const QString& name, double lo, double hi, double defaultValue, QWidget* parent = nullptr);

    void setFormatter(std::function<QString(double)> f);
    void setBipolar(bool on);      // the arc grows from the middle (a -1 ... +1 control)
    void setDiameter(int px);
    double value() const { return value_; }
    double defaultValue() const { return default_; }
    double minimum() const { return lo_; }
    double maximum() const { return hi_; }
    // Without a signal. animate glides the drawn knob to the new value (presets, reset).
    void setValue(double v, bool animate = false);
    // Moves the value by `fraction` of its range, as a drag would (emits valueChanged).
    void nudge(double fraction);
    QString valueText() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

signals:
    void valueChanged(double v);  // only for changes made by the user
    void dragFinished();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
    void focusInEvent(QFocusEvent*) override;
    void focusOutEvent(QFocusEvent*) override;

private:
    void userSet(double v);
    void animateHover(bool in);
    double fraction(double v) const { return hi_ > lo_ ? (v - lo_) / (hi_ - lo_) : 0.0; }
    QRectF dialRect() const;
    QString name_;
    double lo_, hi_, default_, value_, shown_;
    bool bipolar_ = false;
    int diameter_ = 38;
    std::function<QString(double)> format_;
    bool dragging_ = false;
    QPoint anchor_;          // global position the pointer is held at while dragging
    QPoint pressLocal_;
    double dragAcc_ = 0.0;   // unrounded value while dragging
    double hover_ = 0.0;     // 0 ... 1, animated
    QVariantAnimation* glide_ = nullptr;
    QVariantAnimation* hoverAnim_ = nullptr;
};

}  // namespace fl::ui
