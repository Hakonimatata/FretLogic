#pragma once
// The song's settings, as pages for the project bar's popups (gui/project_bar.h): project,
// transcription, tuning & capo and note confidence (ProjectPanel), tempo & grid and fingering
// (TempoPanel). The panels themselves are never shown; each page is a widget of its own.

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
class TempoPanel;

class ProjectPanel : public QWidget {
    Q_OBJECT
public:
    explicit ProjectPanel(Controller* c, QWidget* parent = nullptr);
    enum Page { ProjectPage, TranscriptionPage, TuningPage, ConfidencePage };
    QWidget* page(Page p) const { return pages_[p]; }
    TempoPanel* tempoPanel() const { return tempoPanel_; }

signals:

private:
    void refresh();
    void applyConfidence();
    void detectInstrument();
    Controller* c_;
    QWidget* pages_[4] = {};
    TempoPanel* tempoPanel_ = nullptr;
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
    // Its Tempo and Fingering pages open as popups from the project bar; the panel stays hidden.
    explicit TempoPanel(Controller* c, QWidget* parent = nullptr);
    QWidget* tempoPage() const { return tempoPage_; }
    QWidget* fingeringPage() const { return fingeringPage_; }

private:
    void refresh();
    Controller* c_;
    QWidget* tempoPage_ = nullptr;
    QWidget* fingeringPage_ = nullptr;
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
