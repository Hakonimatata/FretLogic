#pragma once
// Note bar: the selected note on one line under the tab editor (pitch, string, fret, length,
// velocity, confidence, how it plays, lock), and the Positions button that shows the other
// strings it can be played on right in the tab (TabEditor::showPositions). Its height never
// changes: without a selection a one-line hint stands in, so nothing around it moves.

#include <QWidget>

class QComboBox;
class QLabel;
class QSlider;
class QSpinBox;
class QStackedWidget;
class QToolButton;

namespace fl::ui {

class Controller;
class TabEditor;

class Inspector : public QWidget {
    Q_OBJECT
public:
    Inspector(Controller* c, TabEditor* editor, QWidget* parent = nullptr);
    // The positions are drawn in Timeline and Page; the piano roll has no strings.
    void setPositionsAvailable(bool on);
    QToolButton* positionsButton() const { return positions_; }

private:
    void refresh();
    Controller* c_;
    TabEditor* ed_;
    QStackedWidget* stack_;
    QLabel* pitch_;
    QLabel* where_;
    QSpinBox* fret_;
    QToolButton* positions_;
    QComboBox* duration_;
    QSlider* velocity_;
    QLabel* confidence_;
    QLabel* playability_;
    QToolButton* octave_;
    QToolButton* locked_;
    QLabel* timing_;
    int octaveTarget_ = -1;
    bool positionsAvailable_ = true;
};

}  // namespace fl::ui
