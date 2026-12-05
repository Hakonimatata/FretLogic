#pragma once
// Note inspector: properties of the selected note(s) and alternative
// string/fret positions ranked by the fingering optimizer.

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QSlider;
class QSpinBox;
class QStackedWidget;

namespace fl::ui {

class Controller;

class Inspector : public QWidget {
    Q_OBJECT
public:
    explicit Inspector(Controller* c, QWidget* parent = nullptr);

private:
    void refresh();
    Controller* c_;
    QStackedWidget* stack_;
    QLabel* empty_;
    QLabel* pitch_;
    QLabel* where_;
    QSpinBox* fret_;
    QComboBox* duration_;
    QSlider* velocity_;
    QLabel* timing_;
    QLabel* confidence_;
    QLabel* source_;
    QLabel* playability_;
    QCheckBox* locked_;
    QPushButton* octave_;
    QListWidget* alternatives_;
    int octaveTarget_ = -1;
};

}  // namespace fl::ui
