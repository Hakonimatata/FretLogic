#pragma once
// Left side panel: project, recording, transcription, tuning, tempo/grid, fingering and note
// confidence, top to bottom - a short recipe from audio to a working tab.

#include <QElapsedTimer>
#include <QWidget>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSlider;
class QSpinBox;
class QTimer;

namespace fl::ui {

class Controller;

class ProjectPanel : public QWidget {
    Q_OBJECT
public:
    explicit ProjectPanel(Controller* c, QWidget* parent = nullptr);

signals:

private:
    void refresh();
    void applyConfidence();
    void detectInstrument();
    Controller* c_;
    QLineEdit* title_;
    QLabel* file_;
    QComboBox* tuning_;
    QComboBox* frets_;
    QComboBox* capo_;
    QPushButton* detect_;
    QLabel* instrumentHint_;
    QComboBox* mode_;
    QComboBox* noteModel_;
    QCheckBox* techniques_;
    QPushButton* advancedToggle_;
    QWidget* advanced_;
    QSlider* confidence_;
    QLabel* confidenceLabel_;
    QPushButton* deleteHidden_;
    QDoubleSpinBox* onset_;
    QDoubleSpinBox* frame_;
    QSpinBox* minNote_;
    QCheckBox* tempo_;
    QPushButton* analyze_;
    QPushButton* analyzeLoop_;
    QPushButton* cancel_;
    QProgressBar* progress_;
    QLabel* analysisInfo_;
};

class TempoPanel : public QWidget {
    Q_OBJECT
public:
    // embedded: its cards sit inside another panel (no margins, no stretch below).
    explicit TempoPanel(Controller* c, QWidget* parent = nullptr, bool embedded = false);

private:
    void refresh();
    Controller* c_;
    QDoubleSpinBox* bpm_;
    QComboBox* tempoMode_;
    QLabel* tempoInfo_;
    QSpinBox* tsNum_;
    QComboBox* tsDen_;
    QComboBox* grid_;
    QComboBox* preset_;
    QSpinBox* target_;
    // Tap tempo: the times of the recent taps; the tempo is applied when the taps stop.
    QPushButton* tap_ = nullptr;
    QTimer* tapApply_ = nullptr;
    QElapsedTimer tapClock_;
    std::vector<double> taps_;
};

}  // namespace fl::ui
