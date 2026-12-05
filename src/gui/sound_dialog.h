#pragma once
// "Sound" window: the guitar used to play the tab, its tone (round ... bright, finger
// ... pick, body, sustain, per-note variation, dynamics) and the reverb. Changes are
// heard right away (the tab track is re-rendered shortly after the last change).

#include <QDialog>
#include <functional>
#include <vector>

#include "playback/sound.h"

class QComboBox;
class QSlider;
class QLabel;
class QFormLayout;

namespace fl::ui {

class Controller;

class SoundDialog : public QDialog {
    Q_OBJECT
public:
    explicit SoundDialog(Controller* c, QWidget* parent = nullptr);

private:
    struct Control {
        QSlider* slider;
        QLabel* value;
        std::function<double&(SoundSettings&)> field;
        double lo, hi;
        std::function<QString(double)> format;
    };
    QSlider* addSlider(QFormLayout* f, const QString& label, const QString& left, const QString& right,
                       double lo, double hi, std::function<double&(SoundSettings&)> field,
                       std::function<QString(double)> format, const QString& tip);
    void refresh();
    void apply();
    Controller* c_;
    QComboBox* profile_;
    QComboBox* tonePreset_;
    QComboBox* reverbPreset_;
    std::vector<Control> controls_;
    bool updating_ = false;
};

}  // namespace fl::ui
