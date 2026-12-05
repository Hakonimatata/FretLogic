#include "gui/panels.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>

#include "core/paths.h"
#include "guitar/fingering.h"
#include "gui/controller.h"
#include "gui/icons.h"
#include "gui/theme.h"

namespace fl::ui {

namespace {

QLabel* section(const QString& text) {
    auto* l = new QLabel(text.toUpper());
    l->setMinimumWidth(10);
    l->setObjectName("section");
    return l;
}

QFormLayout* form() {
    auto* f = new QFormLayout;
    f->setContentsMargins(0, 2, 0, 2);
    f->setHorizontalSpacing(10);
    f->setVerticalSpacing(6);
    f->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    f->setRowWrapPolicy(QFormLayout::WrapLongRows);  // narrow dock: field goes below its label
    return f;
}

QLabel* muted(const QString& text = {}) {
    auto* l = new QLabel(text);
    l->setObjectName("muted");
    l->setWordWrap(true);
    return l;
}

// Tempo range of a variable map (ignoring the extrapolated tail).
double minBpm(const TempoMap& t) {
    double m = 1e9;
    const auto& b = t.beatTimes();
    for (size_t i = 1; i + 1 < b.size(); ++i) m = std::min(m, 60.0 / (b[i] - b[i - 1]));
    return m == 1e9 ? t.averageBpm() : m;
}
double maxBpm(const TempoMap& t) {
    double m = 0;
    const auto& b = t.beatTimes();
    for (size_t i = 1; i + 1 < b.size(); ++i) m = std::max(m, 60.0 / (b[i] - b[i - 1]));
    return m == 0 ? t.averageBpm() : m;
}

// A titled card (rounded frame) holding one section of a panel; returns its body layout.
QVBoxLayout* addCard(QVBoxLayout* parent, const QString& title) {
    auto* card = new QFrame;
    card->setObjectName("card");
    auto* v = new QVBoxLayout(card);
    v->setContentsMargins(12, 10, 12, 12);
    v->setSpacing(8);
    v->addWidget(section(title));
    parent->addWidget(card);
    return v;
}

// Combo boxes size to a few characters instead of their longest item, so the
// side panels never get wider than the dock (and are not clipped).
void compact(QComboBox* c, int chars = 8) {
    c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    c->setMinimumContentsLength(chars);
    c->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

}  // namespace

// ------------------------------------------------------------------ ProjectPanel

ProjectPanel::ProjectPanel(Controller* c, QWidget* parent) : QWidget(parent), c_(c) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(10, 10, 10, 10);
    v->setSpacing(10);

    QVBoxLayout* card = addCard(v, tr("Project"));
    title_ = new QLineEdit;
    title_->setPlaceholderText(tr("Song title"));
    connect(title_, &QLineEdit::editingFinished, this, [this] { c_->setTitle(title_->text()); });
    card->addWidget(title_);
    file_ = muted();
    file_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    file_->setMinimumWidth(10);
    file_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    card->addWidget(file_);

    card = addCard(v, tr("Recording"));
    audio_ = muted();
    audio_->setMinimumWidth(10);
    audio_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    card->addWidget(audio_);
    auto* importBtn = new QPushButton(tr("Import Audio…"));
    setIcon(importBtn, "import");
    connect(importBtn, &QPushButton::clicked, this, &ProjectPanel::importRequested);
    card->addWidget(importBtn);
    embed_ = new QCheckBox(tr("Store audio in the project"));
    embed_->setToolTip(tr("Off: the project references the audio file next to it (small project files).\n"
                          "On: the audio is copied into the .fretlogic file (portable, larger)."));
    connect(embed_, &QCheckBox::toggled, this, [this](bool on) { c_->setEmbedAudio(on); });
    card->addWidget(embed_);

    card = addCard(v, tr("Transcription"));
    auto* f2 = form();
    mode_ = new QComboBox;
    compact(mode_, 10);
    mode_->addItem(tr("Chords & fingerstyle"));
    mode_->addItem(tr("Single notes only"));
    mode_->setToolTip(tr("Chords & fingerstyle: several notes at once (recommended).\n"
                         "Single notes only: one note at a time, for clean melodies and riffs."));
    connect(mode_, &QComboBox::activated, this, [this](int i) {
        c_->edit(tr("Analysis mode"), [&](Project& p) {
            p.settings.analysis.mode = i == 1 ? AnalysisMode::Monophonic : AnalysisMode::Polyphonic;
        });
    });
    f2->addRow(tr("Music"), mode_);
    noteModel_ = new QComboBox;
    compact(noteModel_, 10);
    noteModel_->addItem(tr("Basic Pitch (fast)"));
    noteModel_->addItem(tr("Guitar (accurate)"));
    if (Controller::guitarModelAvailable()) {
        noteModel_->setToolTip(
            tr("Which network finds the notes.\n"
               "Basic Pitch: about 2 s per minute of audio, followed by guitar clean-up rules.\n"
               "Guitar model: trained on guitar; finds inner voices and makes fewer extra notes\n"
               "(benchmark note F1 0.92 vs 0.82), but takes about 35 s per minute of audio."));
    } else {
        // The model file is optional (about 99 MB): explain how to get it.
        if (auto* m = qobject_cast<QStandardItemModel*>(noteModel_->model())) m->item(1)->setEnabled(false);
        noteModel_->setToolTip(tr("The guitar model is not installed (models/guitar_gaps.onnx).\n"
                                  "Create it with tools/fetch_guitar_model.sh and rebuild."));
    }
    connect(noteModel_, &QComboBox::activated, this, [this](int i) {
        c_->edit(tr("Note model"), [&](Project& p) {
            p.settings.analysis.noteModel = i == 1 ? NoteModel::Guitar : NoteModel::BasicPitch;
        });
    });
    f2->addRow(tr("Note model"), noteModel_);
    techniques_ = new QCheckBox(tr("Detect techniques"));
    techniques_->setToolTip(tr("Detect hammer-ons, pull-offs and slides"));
    connect(techniques_, &QCheckBox::toggled, this, [this](bool on) {
        c_->edit(tr("Technique detection"), [&](Project& p) { p.settings.analysis.detectTechniques = on; });
    });
    tempo_ = new QCheckBox(tr("Detect tempo and bars"));
    tempo_->setToolTip(tr("Finds the beat, the time signature and bar 1 from where the bass falls"));
    connect(tempo_, &QCheckBox::toggled, this, [this](bool on) {
        c_->edit(tr("Tempo detection"), [&](Project& p) { p.settings.analysis.estimateTempo = on; });
    });
    card->addLayout(f2);
    card->addWidget(techniques_);
    card->addWidget(tempo_);

    advancedToggle_ = new QPushButton(tr("Advanced settings"));
    advancedToggle_->setCheckable(true);
    advancedToggle_->setObjectName("flat");
    setIcon(advancedToggle_, "chevron-right");
    card->addWidget(advancedToggle_);
    advanced_ = new QWidget;
    auto* f3 = form();
    advanced_->setLayout(f3);
    advanced_->setVisible(false);
    connect(advancedToggle_, &QPushButton::toggled, this, [this](bool on) {
        advanced_->setVisible(on);
        setIcon(advancedToggle_, on ? "chevron-down" : "chevron-right");
    });
    onset_ = new QDoubleSpinBox;
    onset_->setRange(0.1, 0.9);
    onset_->setSingleStep(0.05);
    onset_->setKeyboardTracking(false);  // arrows apply at once; typed values on Enter
    onset_->setToolTip(tr("Onset sensitivity: lower finds more (and more false) note starts."));
    connect(onset_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        c_->edit(tr("Onset threshold"), [&](Project& p) { p.settings.analysis.onsetThreshold = v; });
    });
    f3->addRow(tr("Onset threshold"), onset_);
    frame_ = new QDoubleSpinBox;
    frame_->setRange(0.1, 0.9);
    frame_->setSingleStep(0.05);
    frame_->setKeyboardTracking(false);
    frame_->setToolTip(tr("How strongly a note must sound to continue: lower = longer notes."));
    connect(frame_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        c_->edit(tr("Note threshold"), [&](Project& p) { p.settings.analysis.frameThreshold = v; });
    });
    f3->addRow(tr("Note threshold"), frame_);
    minNote_ = new QSpinBox;
    minNote_->setRange(20, 500);
    minNote_->setSingleStep(10);
    minNote_->setSuffix(" ms");
    minNote_->setKeyboardTracking(false);
    connect(minNote_, &QSpinBox::valueChanged, this, [this](int v) {
        c_->edit(tr("Minimum note length"), [&](Project& p) { p.settings.analysis.minNoteMs = v; });
    });
    f3->addRow(tr("Shortest note"), minNote_);
    auto* reset = new QPushButton(tr("Reset to Defaults"));
    connect(reset, &QPushButton::clicked, this, [this] {
        c_->edit(tr("Reset analysis settings"), [](Project& p) {
            const AnalysisSettings d;
            p.settings.analysis.onsetThreshold = d.onsetThreshold;
            p.settings.analysis.frameThreshold = d.frameThreshold;
            p.settings.analysis.minNoteMs = d.minNoteMs;
        });
    });
    f3->addRow(QString(), reset);
    card->addWidget(advanced_);

    analyze_ = new QPushButton(tr("Analyze Recording"));
    setIcon(analyze_, "analyze");
    analyze_->setObjectName("primary");
    analyze_->setMinimumHeight(30);
    connect(analyze_, &QPushButton::clicked, this, [this] { c_->analyze(); });
    card->addWidget(analyze_);
    auto* row = new QHBoxLayout;
    analyzeLoop_ = new QPushButton(tr("Analyze Loop"));
    analyzeLoop_->setToolTip(tr("Re-transcribe only the loop range; edited notes elsewhere are kept."));
    connect(analyzeLoop_, &QPushButton::clicked, this, [this] { c_->analyze(c_->loopRange()); });
    row->addWidget(analyzeLoop_);
    cancel_ = new QPushButton(tr("Cancel"));
    setIcon(cancel_, "cancel");
    connect(cancel_, &QPushButton::clicked, c_, &Controller::cancelAnalysis);
    row->addWidget(cancel_);
    card->addLayout(row);
    progress_ = new QProgressBar;
    progress_->setRange(0, 1000);
    progress_->setTextVisible(false);
    progress_->setFixedHeight(6);
    card->addWidget(progress_);
    analysisInfo_ = muted();
    card->addWidget(analysisInfo_);

    card = addCard(v, tr("Tuning & capo"));
    instrumentHint_ = muted();
    instrumentHint_->setWordWrap(true);
    card->addWidget(instrumentHint_);
    auto* f = form();
    tuning_ = new QComboBox;
    compact(tuning_, 10);
    for (const Tuning& t : presetTunings()) tuning_->addItem(QString::fromStdString(t.name + "  (" + t.describe() + ")"));
    connect(tuning_, &QComboBox::activated, this, [this](int i) {
        const Tuning t = presetTunings()[static_cast<size_t>(i)];
        c_->edit(tr("Change tuning"), [&](Project& p) { setTuning(p, t); });
    });
    f->addRow(tr("Tuning"), tuning_);
    capo_ = new QComboBox;
    compact(capo_);
    capo_->addItem(tr("No capo"), 0);
    for (int i = 1; i <= 12; ++i) capo_->addItem(tr("Capo on fret %1").arg(i), i);
    capo_->setToolTip(tr("Fret numbers in the tab are written relative to the capo, as in printed tab."));
    connect(capo_, &QComboBox::activated, this, [this](int i) {
        const int v = capo_->itemData(i).toInt();
        if (v != c_->project().instrument.capo) c_->edit(tr("Capo"), [&](Project& p) { setCapo(p, v); });
    });
    f->addRow(tr("Capo"), capo_);
    frets_ = new QComboBox;
    compact(frets_);
    for (int n = 12; n <= 27; ++n) frets_->addItem(tr("%1 frets").arg(n), n);
    connect(frets_, &QComboBox::activated, this, [this](int i) {
        const int v = frets_->itemData(i).toInt();
        c_->edit(tr("Fret count"), [&](Project& p) { setFretCount(p, v); });
    });
    f->addRow(tr("Neck"), frets_);
    card->addLayout(f);
    detect_ = new QPushButton(tr("Suggest Tuning && Capo…"));
    connect(detect_, &QPushButton::clicked, this, &ProjectPanel::detectInstrument);
    card->addWidget(detect_);

    card = addCard(v, tr("Note confidence"));
    auto* legend = muted();
    legend->setTextFormat(Qt::RichText);
    legend->setText(tr("Detected notes are coloured by how sure the analysis is: "
                       "<span style='color:%1'>&#9632;</span> sure &nbsp;"
                       "<span style='color:%2'>&#9632;</span> unsure &nbsp;"
                       "<span style='color:%3'>&#9632;</span> doubtful")
                        .arg(confidenceColor(0.95).name(), confidenceColor(0.6).name(), confidenceColor(0.3).name()));
    card->addWidget(legend);
    auto* confRow = new QHBoxLayout;
    confRow->addWidget(new QLabel(tr("Hide below")));
    confidence_ = new QSlider(Qt::Horizontal);
    confidence_->setRange(0, 90);
    confidence_->setSingleStep(5);
    confidence_->setPageStep(10);
    confidence_->setToolTip(tr("Hide detected notes the analysis is less sure about. Hidden notes are not played or "
                               "printed, but they are kept: move the slider back to show them again."));
    confRow->addWidget(confidence_, 1);
    confidenceLabel_ = new QLabel;
    confidenceLabel_->setMinimumWidth(36);
    confRow->addWidget(confidenceLabel_);
    card->addLayout(confRow);
    connect(confidence_, &QSlider::valueChanged, this, [this](int value) {
        confidenceLabel_->setText(QString("%1 %").arg(value));
        if (!confidence_->isSliderDown()) applyConfidence();  // keyboard/clicks; drags apply on release
    });
    connect(confidence_, &QSlider::sliderReleased, this, [this] { applyConfidence(); });
    deleteHidden_ = new QPushButton(tr("Delete Hidden Notes"));
    deleteHidden_->setToolTip(tr("Permanently remove the notes the filter hides (undoable)."));
    connect(deleteHidden_, &QPushButton::clicked, this, [this] {
        c_->edit(tr("Delete hidden notes"), [](Project& p) { deleteHiddenNotes(p); });
    });
    card->addWidget(deleteHidden_);
    v->addStretch(1);

    connect(c_, &Controller::projectChanged, this, &ProjectPanel::refresh);
    connect(c_, &Controller::audioChanged, this, &ProjectPanel::refresh);
    connect(c_, &Controller::fileChanged, this, &ProjectPanel::refresh);
    connect(c_, &Controller::playbackSettingsChanged, this, &ProjectPanel::refresh);
    connect(c_, &Controller::analysisStarted, this, [this] {
        progress_->setValue(0);
        analysisInfo_->setText(tr("Transcribing…"));
        refresh();
    });
    connect(c_, &Controller::analysisProgress, this, [this](double p) { progress_->setValue(static_cast<int>(p * 1000)); });
    connect(c_, &Controller::analysisFinished, this, [this](bool ok, const QString& msg) {
        progress_->setValue(ok ? 1000 : 0);
        analysisInfo_->setText(msg);
        refresh();
    });
    refresh();
}

void ProjectPanel::refresh() {
    const Project& p = c_->project();
    const QSignalBlocker b1(title_), b2(embed_), b3(tuning_), b4(frets_), b5(capo_), b6(mode_), b7(onset_), b8(frame_),
        b9(minNote_), b10(tempo_), b11(techniques_), b12(confidence_);
    if (!title_->hasFocus()) title_->setText(QString::fromStdString(p.title));
    // Tuning and capo come after the analysis: changing them keeps every note's pitch and
    // finds new strings and frets, so they can be set (or suggested) once the notes are in.
    const bool hasNotes = !p.notes.empty();
    instrumentHint_->setText(hasNotes ? tr("Changing these keeps every note's pitch and re-fingers the tab.")
                                      : tr("Set them now if you know them, or analyze first and let FretLogic "
                                           "suggest them from the notes."));
    detect_->setEnabled(hasNotes && !c_->analysisRunning());
    detect_->setToolTip(hasNotes ? tr("Ranks the tunings and capo positions by how naturally the transcribed notes\n"
                                      "lie on the neck in each (little hand movement, open strings).\n"
                                      "The tuning is usually right; the capo is a guess when several fit.")
                                 : tr("Analyze the recording first: the suggestion is based on the notes."));
    file_->setText(c_->filePath() ? QString::fromStdWString(c_->filePath()->wstring()) : tr("Not saved yet"));
    if (p.audio) {
        const QString name = QString::fromStdWString(utf8ToPath(p.audio->path).filename().wstring());
        QString info = QString("%1\n%2 Hz · %3 ch · %4:%5")
                           .arg(name)
                           .arg(p.audio->sampleRate)
                           .arg(p.audio->channels)
                           .arg(static_cast<int>(p.audio->durationS) / 60)
                           .arg(static_cast<int>(p.audio->durationS) % 60, 2, 10, QChar('0'));
        if (c_->audioMissing()) info += tr("\nFile not found — use File › Relink Audio");
        audio_->setText(info);
        embed_->setEnabled(true);
        embed_->setChecked(p.audio->embedded);
    } else {
        audio_->setText(tr("No recording. Import a WAV, FLAC or MP3 file — or write tab by hand."));
        embed_->setEnabled(false);
        embed_->setChecked(false);
    }
    int ti = -1;
    for (size_t i = 0; i < presetTunings().size(); ++i)
        if (presetTunings()[i].openPitches == p.instrument.tuning.openPitches) ti = static_cast<int>(i);
    if (ti < 0) {
        if (tuning_->count() == static_cast<int>(presetTunings().size()))
            tuning_->addItem(QString::fromStdString(p.instrument.tuning.describe()));
        else
            tuning_->setItemText(tuning_->count() - 1, QString::fromStdString(p.instrument.tuning.describe()));
        ti = tuning_->count() - 1;
    }
    tuning_->setCurrentIndex(ti);
    frets_->setCurrentIndex(frets_->findData(p.instrument.fretCount));
    capo_->setCurrentIndex(capo_->findData(p.instrument.capo));
    mode_->setCurrentIndex(p.settings.analysis.mode == AnalysisMode::Monophonic ? 1 : 0);
    noteModel_->setCurrentIndex(
        p.settings.analysis.noteModel == NoteModel::Guitar && Controller::guitarModelAvailable() ? 1 : 0);
    techniques_->setChecked(p.settings.analysis.detectTechniques);
    if (!confidence_->isSliderDown()) confidence_->setValue(static_cast<int>(std::lround(p.settings.minConfidence * 100)));
    confidenceLabel_->setText(QString("%1 %").arg(confidence_->value()));
    int hidden = 0;
    for (const auto& n : p.notes) hidden += fl::isVisible(p, n) ? 0 : 1;
    deleteHidden_->setEnabled(hidden > 0);
    deleteHidden_->setText(hidden > 0 ? tr("Delete %1 Hidden Notes").arg(hidden) : tr("Delete Hidden Notes"));
    onset_->setValue(p.settings.analysis.onsetThreshold);
    frame_->setValue(p.settings.analysis.frameThreshold);
    minNote_->setValue(static_cast<int>(p.settings.analysis.minNoteMs));
    tempo_->setChecked(p.settings.analysis.estimateTempo);
    const bool running = c_->analysisRunning();
    analyze_->setEnabled(c_->hasAudio() && !running);
    analyzeLoop_->setEnabled(c_->hasAudio() && !running && c_->loopRange().has_value());
    cancel_->setEnabled(running);
    progress_->setVisible(running || progress_->value() > 0);
    if (!running && p.analysis.analyzed && analysisInfo_->text().isEmpty())
        analysisInfo_->setText(tr("Analyzed %1 · %2").arg(QString::fromStdString(p.analysis.analyzedAt),
                                                          QString::fromStdString(p.analysis.model)));
}

void ProjectPanel::applyConfidence() {
    const double v = confidence_->value() / 100.0;
    if (std::abs(v - c_->project().settings.minConfidence) < 1e-6) return;
    c_->edit(tr("Confidence filter"), [&](Project& p) { setMinConfidence(p, v); });
}

// ------------------------------------------------------------------ TempoPanel

TempoPanel::TempoPanel(Controller* c, QWidget* parent) : QWidget(parent), c_(c) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(10, 10, 10, 10);
    v->setSpacing(10);
    QVBoxLayout* card = addCard(v, tr("Tempo & grid"));
    auto* f = form();
    bpm_ = new QDoubleSpinBox;
    bpm_->setRange(20, 400);
    bpm_->setDecimals(1);
    bpm_->setSuffix(" BPM");
    bpm_->setKeyboardTracking(false);
    bpm_->setMinimumWidth(64);
    bpm_->setToolTip(tr("Typing a tempo makes it constant. Use the halve/double buttons to fix double- or half-time "
                        "detection."));
    connect(bpm_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (std::abs(v - c_->project().tempoMap.averageBpm()) < 0.05) return;
        const double dur = c_->durationS();
        c_->edit(tr("Set tempo"), [&](Project& p) { setTempo(p, v, dur); });
    });
    auto* bpmRow = new QHBoxLayout;
    bpmRow->addWidget(bpm_, 1);
    auto* half = new QPushButton(QString::fromUtf8("÷2"));
    half->setToolTip(tr("Halve the tempo (fix double-time detection)"));
    half->setFixedWidth(38);
    half->setStyleSheet("padding: 4px 0px;");
    connect(half, &QPushButton::clicked, this, [this] {
        const double dur = c_->durationS();
        c_->edit(tr("Halve tempo"), [&](Project& p) { scaleTempo(p, 1, 2, dur); });
    });
    auto* dbl = new QPushButton("×2");
    dbl->setToolTip(tr("Double the tempo (fix half-time detection)"));
    dbl->setFixedWidth(38);
    dbl->setStyleSheet("padding: 4px 0px;");
    connect(dbl, &QPushButton::clicked, this, [this] {
        const double dur = c_->durationS();
        c_->edit(tr("Double tempo"), [&](Project& p) { scaleTempo(p, 2, 1, dur); });
    });
    bpmRow->addWidget(half);
    bpmRow->addWidget(dbl);
    // Tap tempo: click along with the music (or the recording while it plays). The button
    // shows the tapped tempo; it is applied (constant, one undo step) when the taps stop.
    tap_ = new QPushButton(tr("Tap Tempo"));
    tap_->setToolTip(tr("Tap tempo: click in time with the beat (at least 3 taps); the tempo is set when you stop"));
    tap_->setFocusPolicy(Qt::NoFocus);  // Space keeps playing/pausing
    tapApply_ = new QTimer(this);
    tapApply_->setSingleShot(true);
    tapApply_->setInterval(1600);
    tapClock_.start();
    connect(tap_, &QPushButton::pressed, this, [this] {
        const double now = tapClock_.elapsed() / 1000.0;
        if (!taps_.empty() && now - taps_.back() > 2.0) taps_.clear();  // a new series
        taps_.push_back(now);
        if (taps_.size() > 8) taps_.erase(taps_.begin());
        const double bpm = tapTempoBpm(taps_);
        tap_->setText(bpm > 0 ? tr("%1 BPM").arg(std::lround(bpm)) : QString(taps_.size() == 1 ? "•" : "••"));
        tapApply_->start();
    });
    connect(tapApply_, &QTimer::timeout, this, [this] {
        const double bpm = tapTempoBpm(taps_);
        const int n = static_cast<int>(taps_.size());
        taps_.clear();
        tap_->setText(tr("Tap Tempo"));
        if (bpm < 20 || bpm > 400) return;
        const double dur = c_->durationS();
        if (c_->edit(tr("Tap tempo"), [&](Project& p) { setTempo(p, bpm, dur); }))
            emit c_->status(tr("Tempo set to %1 BPM from %2 taps").arg(bpm, 0, 'f', 1).arg(n), 5000);
    });
    f->addRow(tr("Tempo"), bpmRow);
    tempoMode_ = new QComboBox;
    compact(tempoMode_);
    tempoMode_->addItem(tr("Follow the performance"));
    tempoMode_->addItem(tr("Constant tempo"));
    tempoMode_->setToolTip(tr("Follow the performance: bars and beats follow the player's timing (from the analysis).\n"
                              "Constant tempo: one straight tempo for the whole song."));
    connect(tempoMode_, &QComboBox::activated, this, [this](int i) {
        const double dur = c_->durationS();
        if (i == 1) c_->edit(tr("Make tempo constant"), [&](Project& p) { makeTempoConstant(p, dur); });
        else c_->edit(tr("Follow performance tempo"), [&](Project& p) { followPerformanceTempo(p, dur); });
    });
    f->addRow(tr("Timing"), tempoMode_);
    tempoInfo_ = muted();
    f->addRow(QString(), tempoInfo_);

    auto* tsRow = new QHBoxLayout;
    tsNum_ = new QSpinBox;
    tsNum_->setRange(1, 16);
    tsNum_->setKeyboardTracking(false);
    tsDen_ = new QComboBox;
    compact(tsDen_, 2);
    for (int d : {2, 4, 8, 16}) tsDen_->addItem(QString::number(d), d);
    auto applyTs = [this] {
        const TimeSignature ts{tsNum_->value(), tsDen_->currentData().toInt()};
        if (ts == c_->project().tempoMap.timeSignature()) return;
        c_->edit(tr("Time signature"), [&](Project& p) { setTimeSignature(p, ts); });
    };
    connect(tsNum_, &QSpinBox::valueChanged, this, applyTs);
    connect(tsDen_, &QComboBox::activated, this, applyTs);
    tsRow->addWidget(tsNum_);
    tsRow->addWidget(new QLabel("/"));
    tsRow->addWidget(tsDen_);
    tsRow->addStretch(1);
    f->addRow(tr("Meter"), tsRow);

    grid_ = new QComboBox;
    compact(grid_);
    const std::pair<QString, Subdivision> grids[] = {{tr("Quarter notes"), Subdivision::Quarter},
                                                     {tr("Eighth notes"), Subdivision::Eighth},
                                                     {tr("Sixteenth notes"), Subdivision::Sixteenth},
                                                     {tr("32nd notes"), Subdivision::ThirtySecond},
                                                     {tr("Eighth triplets"), Subdivision::EighthTriplet},
                                                     {tr("Sixteenth triplets"), Subdivision::SixteenthTriplet}};
    for (const auto& [label, s] : grids) grid_->addItem(label, static_cast<int>(s));
    grid_->setToolTip(tr("Rhythmic grid that detected notes snap to. Changing it re-quantizes from the measured timing."));
    connect(grid_, &QComboBox::activated, this, [this] {
        const auto s = static_cast<Subdivision>(grid_->currentData().toInt());
        c_->edit(tr("Grid"), [&](Project& p) { setGrid(p, s); });
    });
    f->addRow(tr("Grid"), grid_);
    card->addLayout(f);
    auto* downbeat = new QPushButton(tr("Set Bar 1 at Playhead"));
    downbeat->setToolTip(tr("Align the first downbeat with the current playback position."));
    connect(downbeat, &QPushButton::clicked, this, [this] {
        const double t = c_->positionS(), dur = c_->durationS();
        c_->edit(tr("Set downbeat"), [&](Project& p) { setDownbeat(p, t, dur); });
    });
    auto* beatRow = new QHBoxLayout;
    beatRow->addWidget(tap_, 1);
    beatRow->addWidget(downbeat, 2);
    card->addLayout(beatRow);

    card = addCard(v, tr("Fingering"));
    auto* f2 = form();
    preset_ = new QComboBox;
    compact(preset_, 10);
    const std::pair<QString, FingeringPreset> presets[] = {
        {tr("Easiest to play"), FingeringPreset::Easiest},
        {tr("Minimum hand movement"), FingeringPreset::MinimumMovement},
        {tr("Beginner (open position)"), FingeringPreset::Beginner},
        {tr("Advanced (allow stretches)"), FingeringPreset::Advanced},
        {tr("Near a position"), FingeringPreset::NearPosition}};
    for (const auto& [label, pr] : presets) preset_->addItem(label, static_cast<int>(pr));
    f2->addRow(tr("Style"), preset_);
    target_ = new QSpinBox;
    target_->setRange(0, 19);
    target_->setPrefix(tr("Fret "));
    target_->setKeyboardTracking(false);
    f2->addRow(tr("Position"), target_);
    auto applyPreset = [this] {
        const auto pr = static_cast<FingeringPreset>(preset_->currentData().toInt());
        const int t = target_->value();
        c_->edit(tr("Fingering style"), [&](Project& p) { setFingeringPreset(p, pr, t); });
    };
    connect(preset_, &QComboBox::activated, this, applyPreset);
    connect(target_, &QSpinBox::valueChanged, this, applyPreset);
    card->addLayout(f2);
    auto* reopt = new QPushButton(tr("Re-optimize Fingering"));
    reopt->setToolTip(tr("Recompute strings and frets for all notes. Locked notes (set by you) are kept."));
    connect(reopt, &QPushButton::clicked, this, [this] {
        c_->edit(tr("Re-optimize fingering"), [](Project& p) { reoptimizeFingering(p); });
    });
    card->addWidget(reopt);
    auto* unlock = new QPushButton(tr("Unlock All Notes"));
    connect(unlock, &QPushButton::clicked, this, [this] {
        IdSet all;
        for (const auto& n : c_->project().notes) all.insert(n.id);
        c_->edit(tr("Unlock all"), [&](Project& p) { setLocked(p, all, false); });
    });
    card->addWidget(unlock);
    v->addStretch(1);  // cards keep their height; spare room goes below them

    connect(c_, &Controller::projectChanged, this, &TempoPanel::refresh);
    refresh();
}

void TempoPanel::refresh() {
    const Project& p = c_->project();
    const QSignalBlocker b1(bpm_), b2(tsNum_), b3(tsDen_), b4(grid_), b5(preset_), b6(target_), b7(tempoMode_);
    tempoMode_->setCurrentIndex(p.tempoMap.isConstant() ? 1 : 0);
    tempoMode_->setEnabled(p.analysis.trackedBeats.size() >= 4 || !p.tempoMap.isConstant());
    if (!bpm_->hasFocus()) bpm_->setValue(p.tempoMap.averageBpm());
    QString info = p.tempoMap.isConstant()
                       ? tr("Constant")
                       : tr("Varies %1-%2 BPM").arg(std::lround(minBpm(p.tempoMap))).arg(std::lround(maxBpm(p.tempoMap)));
    if (p.tempoFromAnalysis && p.analysis.analyzed)
        info += tr(" · detected, confidence %1 %").arg(std::lround(p.analysis.tempoConfidence * 100));
    info += tr(" · bar 1 at %1 s").arg(p.tempoMap.firstBeat(), 0, 'f', 2);
    tempoInfo_->setText(info);
    tsNum_->setValue(p.tempoMap.timeSignature().numerator);
    tsDen_->setCurrentIndex(tsDen_->findData(p.tempoMap.timeSignature().denominator));
    grid_->setCurrentIndex(grid_->findData(static_cast<int>(p.settings.grid)));
    preset_->setCurrentIndex(preset_->findData(static_cast<int>(p.settings.fingering)));
    target_->setValue(p.settings.targetPosition);
    target_->setEnabled(p.settings.fingering == FingeringPreset::NearPosition);
}

void ProjectPanel::detectInstrument() {
    const Project& p = c_->project();
    QMenu menu(this);
    if (p.notes.size() < 8) {
        menu.addAction(tr("Analyze a recording first"))->setEnabled(false);
        menu.exec(detect_->mapToGlobal(QPoint(0, detect_->height())));
        return;
    }
    const auto list = guessInstrument(p.notes, p.instrument, weightsFor(p.settings.fingering, p.settings.targetPosition));
    if (list.empty()) menu.addAction(tr("No tuning fits these notes"))->setEnabled(false);
    for (size_t i = 0; i < list.size() && i < 5; ++i) {
        const InstrumentGuess g = list[i];
        QString text = QString::fromStdString(g.tuning.name) + "  ·  " +
                       (g.capo == 0 ? tr("no capo") : tr("capo %1").arg(g.capo));
        if (i == 0) text += tr("  — best match");
        if (g.tuning.openPitches == p.instrument.tuning.openPitches && g.capo == p.instrument.capo)
            text += tr("  (current)");
        QAction* a = menu.addAction(text);
        a->setToolTip(tr("%1 % open strings").arg(std::lround(g.openStringShare * 100)));
        connect(a, &QAction::triggered, this, [this, g] {
            c_->edit(tr("Detected tuning and capo"), [&](Project& pr) {
                setTuning(pr, g.tuning);
                setCapo(pr, g.capo);
            });
        });
    }
    menu.setToolTipsVisible(true);
    menu.exec(detect_->mapToGlobal(QPoint(0, detect_->height())));
}

}  // namespace fl::ui
