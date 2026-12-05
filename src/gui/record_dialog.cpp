#include "gui/record_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QApplication>
#include <QDateTime>
#include <QFile>
#include <QTextStream>
#include <QDir>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <chrono>
#include <cmath>

#include "analysis/basic_pitch.h"
#include "audio/audio_file.h"
#include "audio_io/audio_input.h"
#include "core/paths.h"
#include "core/pitch.h"
#include "gui/controller.h"
#include "gui/icons.h"
#include "gui/theme.h"

namespace fl::ui {

namespace {
// Input boost with a soft limit above 0.9 (tanh knee), so a boosted peak bends instead
// of clipping.
void applyInputGain(std::vector<float>& x, float gain) {
    if (gain == 1.f) return;
    for (float& v : x) {
        const float y = v * gain, a = std::abs(y);
        v = a <= 0.9f ? y : std::copysign(0.9f + 0.1f * std::tanh((a - 0.9f) / 0.1f), y);
    }
}
}  // namespace

// The last few seconds of the live transcription as a scrolling tab: one line per
// string, fret numbers placed by time, the newest audio at the right edge.
class LiveTabView : public QWidget {
public:
    explicit LiveTabView(int strings, QWidget* parent = nullptr) : QWidget(parent), strings_(strings) {
        setMinimumSize(560, 34 + strings * 22);
    }
    void setNotes(std::vector<LiveNote> notes, double nowS) {
        notes_ = std::move(notes);
        now_ = nowS;
        update();
    }
    void setNow(double nowS) {
        now_ = nowS;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& c = colors();
        p.fillRect(rect(), c.surface);
        const double top = 22, gap = (height() - top - 12) / std::max(1, strings_ - 1);
        const double right = width() - 16.0, left = 12.0;
        const double pxPerS = (right - left) / kWindowS;
        // Second ticks.
        p.setFont(QFont(font().family(), 8));
        for (int s = static_cast<int>(std::floor(now_ - kWindowS)); s <= now_; ++s) {
            if (s < 0) continue;
            const double x = right - (now_ - s) * pxPerS;
            p.setPen(c.beatLine);
            p.drawLine(QPointF(x, top - 6), QPointF(x, height() - 6.0));
            p.setPen(c.textFaint);
            p.drawText(QPointF(x + 3, 12), QString("%1 s").arg(s));
        }
        p.setPen(QPen(c.staffLine, 1));
        for (int s = 0; s < strings_; ++s) p.drawLine(QPointF(left, top + s * gap), QPointF(right, top + s * gap));
        p.setPen(QPen(c.accent, 1.5));
        p.drawLine(QPointF(right, top - 8), QPointF(right, height() - 4.0));
        QFont f(font().family(), 10);
        f.setBold(true);
        p.setFont(f);
        for (const LiveNote& n : notes_) {
            if (n.onsetS < now_ - kWindowS - 0.5) continue;
            const double x = right - (now_ - n.onsetS) * pxPerS;
            const double y = top + (n.position.string - 1) * gap;
            const double len = std::max(0.0, (std::min(n.offsetS, now_) - n.onsetS) * pxPerS);
            const QColor col = n.confidence < 0.4 ? c.lowConfidence : n.confidence < 0.6 ? c.midConfidence : c.text;
            QColor tail = col;
            tail.setAlpha(60);
            p.setPen(QPen(tail, 3, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(x, y), QPointF(x + len, y));
            const QString t = QString::number(n.position.fret);
            const QRectF box(x - 9, y - 9, t.size() > 1 ? 22 : 18, 18);
            p.setPen(Qt::NoPen);
            p.setBrush(c.surface);
            p.drawRoundedRect(box, 4, 4);
            p.setPen(col);
            p.drawText(box, Qt::AlignCenter, t);
        }
    }

private:
    static constexpr double kWindowS = 10.0;
    int strings_;
    std::vector<LiveNote> notes_;
    double now_ = 0.0;
};

class LevelMeter : public QWidget {
public:
    explicit LevelMeter(QWidget* parent = nullptr) : QWidget(parent) { setFixedHeight(18); }
    void setLevel(float peak) {
        // Falls back slowly; holds a clip warning for a second.
        level_ = std::max(peak, level_ * 0.85f);
        if (peak >= 0.99f) clipTicks_ = 30;
        else if (clipTicks_ > 0) --clipTicks_;
        update();
    }
    bool clipping() const { return clipTicks_ > 0; }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const Palette& c = colors();
        const QRectF bar(0, height() / 2.0 - 5, width(), 10);  // centred on the form row
        p.fillRect(bar, c.raised);
        // dB scale: -60 dB .. 0 dB.
        const double db = 20.0 * std::log10(std::max(1e-6f, level_));
        const double frac = std::clamp((db + 60.0) / 60.0, 0.0, 1.0);
        const QColor col = clipTicks_ > 0 ? c.lowConfidence : db > -6 ? c.midConfidence : c.waveform;
        p.fillRect(QRectF(0, bar.top(), width() * frac, bar.height()), col);
    }

private:
    float level_ = 0.f;
    int clipTicks_ = 0;
};

RecordDialog::RecordDialog(Controller* controller, QWidget* parent)
    : QDialog(parent), c_(controller), instrument_(controller->project().instrument),
      input_(std::make_unique<AudioInput>()) {
    setWindowTitle(tr("Record"));
    auto* v = new QVBoxLayout(this);

    auto* form = new QFormLayout;
    device_ = new QComboBox;
    for (const InputDeviceInfo& d : input_->devices())
        device_->addItem(QString::fromStdString(d.name) + (d.isDefault ? tr(" (default)") : QString()));
    if (device_->count() == 0) device_->addItem(tr("No recording device found"));
    channel_ = new QComboBox;
    channel_->addItem(tr("Both channels (mixed)"));
    channel_->addItem(tr("Input 1 / left"));
    channel_->addItem(tr("Input 2 / right"));
    channel_->setToolTip(tr("A guitar plugged into one input of an audio interface usually arrives on one channel only."));
    meter_ = new LevelMeter;
    form->addRow(tr("Input"), device_);
    form->addRow(tr("Channel"), channel_);
    form->addRow(tr("Level"), meter_);
    {
        auto* gainRow = new QHBoxLayout;
        gainSlider_ = new QSlider(Qt::Horizontal);
        gainSlider_->setRange(0, 30);
        gainSlider_->setToolTip(tr("Boost a quiet input (for example a laptop microphone). The live notes, the meter and the "
                                   "saved take get the boost; loud peaks are softly limited instead of clipping.\n"
                                   "The gain of a take can also be changed later: right-click its clip > Clip Gain."));
        gainLabel_ = new QLabel;
        gainLabel_->setMinimumWidth(48);
        gainRow->addWidget(gainSlider_, 1);
        gainRow->addWidget(gainLabel_);
        connect(gainSlider_, &QSlider::valueChanged, this, [this](int db) {
            inputGain_ = static_cast<float>(std::pow(10.0, db / 20.0));
            gainLabel_->setText(tr("+%1 dB").arg(db));
            QSettings().setValue("record/gainDb", db);
        });
        const int saved = QSettings().value("record/gainDb", 0).toInt();
        gainSlider_->setValue(saved);
        inputGain_ = static_cast<float>(std::pow(10.0, saved / 20.0));
        gainLabel_->setText(tr("+%1 dB").arg(saved));
        form->addRow(tr("Boost"), gainRow);
    }
    if (c_->hasAudio()) {
        startS_ = c_->positionS();
        placement_ = new QComboBox;
        placement_->addItem(tr("On a new lane from the playhead (layer)"));
        placement_->addItem(tr("Over the recording from the playhead (overwrite)"));
        placement_->addItem(tr("In a new project (replaces everything)"));
        placement_->setToolTip(tr("Layer: the take is added under the other lanes and both are heard.\n"
                                  "Overwrite: the take replaces the top lane where it was recorded.\n"
                                  "Drag the clip in the timeline afterwards to line it up."));
        playAlong_ = new QCheckBox(tr("Play the song while recording (use headphones)"));
        playAlong_->setChecked(true);
        connect(placement_, &QComboBox::currentIndexChanged, this, [this](int i) { playAlong_->setEnabled(i != 2); });
        const int s = static_cast<int>(startS_);
        form->addRow(tr("Put the take"), placement_);
        form->addRow(tr("Starts at"), new QLabel(QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'))));
        form->addRow(QString(), playAlong_);
    }
    v->addLayout(form);

    auto* row = new QHBoxLayout;
    record_ = new QPushButton(tr("Record"));
    record_->setObjectName("record");
    setIcon(record_, "record");
    record_->setDefault(true);
    record_->setMinimumWidth(110);
    time_ = new QLabel("0:00");
    time_->setMinimumWidth(48);
    hint_ = new QLabel(tr("Live notes from Basic Pitch; tuning: %1, capo %2.")
                           .arg(QString::fromStdString(instrument_.tuning.describe()))
                           .arg(instrument_.capo));
    hint_->setObjectName("muted");
    row->addWidget(record_);
    row->addWidget(time_);
    row->addWidget(hint_, 1);
    v->addLayout(row);

    view_ = new LiveTabView(instrument_.stringCount());
    v->addWidget(view_, 1);

    const bool guitar = c_->project().settings.analysis.noteModel == NoteModel::Guitar;
    analyze_ = new QCheckBox(guitar ? tr("Analyze the take when I use it (Guitar model, about 35 s per minute)")
                                    : tr("Analyze the take when I use it (Basic Pitch)"));
    analyze_->setChecked(true);
    v->addWidget(analyze_);

    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    use_ = new QPushButton(tr("Use Take"));
    use_->setEnabled(false);
    auto* cancel = new QPushButton(tr("Discard"));
    buttons->addWidget(use_);
    buttons->addWidget(cancel);
    v->addLayout(buttons);

    connect(record_, &QPushButton::clicked, this, &RecordDialog::toggleRecording);
    connect(use_, &QPushButton::clicked, this, &RecordDialog::useTake);
    connect(cancel, &QPushButton::clicked, this, &RecordDialog::reject);
    timer_ = new QTimer(this);
    timer_->setInterval(33);
    connect(timer_, &QTimer::timeout, this, &RecordDialog::tick);
    resize(760, 360);
}

RecordDialog::~RecordDialog() {
    stopLive();
    input_->stop();
}

bool RecordDialog::analyzeAfter() const { return analyze_->isChecked(); }

RecordDialog::Placement RecordDialog::placement() const {
    if (!placement_) return Placement::NewProject;
    switch (placement_->currentIndex()) {
        case 0: return Placement::Layer;
        case 1: return Placement::Overwrite;
        default: return Placement::NewProject;
    }
}

void RecordDialog::runSmokeTest(double seconds, const QString& screenshot, const QString& log) {
    show();
    startRecording();
    QTimer::singleShot(static_cast<int>(seconds * 1000), this, [this, screenshot, log] {
        stopRecording();
        if (!screenshot.isEmpty()) grab().save(screenshot);
        QString error;
        size_t notes = 0;
        {
            std::lock_guard lock(notesMutex_);
            error = QString::fromStdString(liveError_);
            notes = liveNotes_.size();
        }
        QFile f(log);
        if (!log.isEmpty() && f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream out(&f);
            out << "device=" << QString::fromStdString(input_->deviceName()) << '\n';
            out << "rate=" << takeRate_ << " samples=" << take_.size() << " seconds="
                << (takeRate_ > 0 ? static_cast<double>(take_.size()) / takeRate_ : 0.0) << '\n';
            out << "notes=" << notes << " error=" << (error.isEmpty() ? QString("none") : error)
                << " input_error=" << QString::fromStdString(input_->error()) << '\n';
        }
        take_.clear();  // no discard question
        QApplication::quit();
    });
}

void RecordDialog::toggleRecording() {
    if (input_->isRecording()) stopRecording();
    else startRecording();
}

void RecordDialog::startRecording() {
    if (!take_.empty() &&
        QMessageBox::question(this, tr("Record again"), tr("Discard the current take and record a new one?")) !=
            QMessageBox::Yes)
        return;
    try {
        if (!model_) model_ = std::make_unique<BasicPitchModel>(std::filesystem::path(Controller::modelPath().toStdWString()));
    } catch (const std::exception& e) {
        QMessageBox::critical(this, tr("Record"), QString::fromStdString(e.what()));
        return;
    }
    const InputChannel ch = static_cast<InputChannel>(channel_->currentIndex());
    if (!input_->start(device_->currentIndex(), ch)) {
        QMessageBox::critical(this, tr("Record"), QString::fromStdString(input_->error()));
        return;
    }
    inputStarted_ = std::chrono::steady_clock::now();
    leadS_ = 0.0;
    take_.clear();
    use_->setEnabled(false);
    device_->setEnabled(false);
    channel_->setEnabled(false);
    record_->setText(tr("Stop"));
    AnalysisSettings s = c_->project().settings.analysis;
    s.noteModel = NoteModel::BasicPitch;
    live_ = std::make_unique<LiveTranscriber>(*model_, input_->sampleRate(), instrument_, s);
    {
        std::lock_guard lock(notesMutex_);
        liveNotes_.clear();
        liveError_.clear();
        notesChanged_ = true;
    }
    liveRunning_ = true;
    liveThread_ = std::thread([this] { liveLoop(); });
    timer_->start();
    if (placement_) placement_->setEnabled(false);
    if (placement() != Placement::NewProject && playAlong_ && playAlong_->isChecked()) {
        c_->seek(startS_);
        c_->play();
        playingAlong_ = true;
        leadS_ = std::chrono::duration<double>(std::chrono::steady_clock::now() - inputStarted_).count() +
                 c_->outputLatencyS();
    }
}

void RecordDialog::liveLoop() {
    size_t read = 0;
    std::vector<float> buf;
    try {
        while (liveRunning_) {
            const auto t0 = std::chrono::steady_clock::now();
            buf.clear();
            read = input_->read(read, buf);
            applyInputGain(buf, inputGain_);
            live_->push(buf.data(), buf.size());
            live_->update();
            {
                std::lock_guard lock(notesMutex_);
                liveNotes_ = live_->notes();
                notesChanged_ = true;
            }
            // About four updates a second.
            std::this_thread::sleep_until(t0 + std::chrono::milliseconds(250));
        }
        // The rest of the take after Stop.
        buf.clear();
        input_->read(read, buf);
        applyInputGain(buf, inputGain_);
        live_->push(buf.data(), buf.size());
        live_->update();
        std::lock_guard lock(notesMutex_);
        liveNotes_ = live_->notes();
        notesChanged_ = true;
    } catch (const std::exception& e) {
        std::lock_guard lock(notesMutex_);
        liveError_ = e.what();
    }
}

void RecordDialog::stopLive() {
    liveRunning_ = false;
    if (liveThread_.joinable()) liveThread_.join();
}

void RecordDialog::stopRecording() {
    input_->stop();  // the recording stays readable
    if (playingAlong_) {
        c_->pause();
        c_->seek(startS_);
        playingAlong_ = false;
    }
    if (placement_) placement_->setEnabled(true);
    stopLive();
    timer_->stop();
    tick();
    take_ = input_->recording();
    applyInputGain(take_, inputGain_);
    takeRate_ = input_->sampleRate();
    record_->setText(tr("Record"));
    device_->setEnabled(true);
    channel_->setEnabled(true);
    use_->setEnabled(take_.size() > static_cast<size_t>(takeRate_ / 2));
    use_->setDefault(true);
}

void RecordDialog::tick() {
    meter_->setLevel(input_->takePeak() * inputGain_);
    const double now = input_->sampleRate() > 0 ? static_cast<double>(input_->frames()) / input_->sampleRate() : 0.0;
    const int secs = static_cast<int>(now);
    time_->setText(QString("%1:%2").arg(secs / 60).arg(secs % 60, 2, 10, QChar('0')));
    std::vector<LiveNote> notes;
    bool changed = false;
    QString error;
    {
        std::lock_guard lock(notesMutex_);
        if (notesChanged_) {
            notes = liveNotes_;
            notesChanged_ = false;
            changed = true;
        }
        error = QString::fromStdString(liveError_);
    }
    if (!error.isEmpty()) hint_->setText(tr("Live transcription stopped: %1").arg(error));
    else if (meter_->clipping()) hint_->setText(tr("The input is clipping: turn the gain down."));
    else if (input_->isRecording() && changed)
        hint_->setText(tr("Listening… %n note(s)", nullptr, static_cast<int>(notes.size())));
    if (changed) view_->setNotes(std::move(notes), now);
    else view_->setNow(now);
}

void RecordDialog::useTake() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/FretLogic/Recordings";
    QDir().mkpath(dir);
    const QString path = dir + "/Take " + QDateTime::currentDateTime().toString("yyyy-MM-dd HH-mm-ss") + ".wav";
    try {
        writeWav16(std::filesystem::path(path.toStdWString()), take_, 1, takeRate_);
    } catch (const std::exception& e) {
        QMessageBox::critical(this, tr("Record"), tr("Could not save the take: %1").arg(e.what()));
        return;
    }
    takePath_ = path;
    accept();
}

void RecordDialog::reject() {
    if (input_->isRecording()) stopRecording();
    if (!take_.empty() &&
        QMessageBox::question(this, tr("Discard take"), tr("Discard the recorded take?")) != QMessageBox::Yes)
        return;
    QDialog::reject();
}

}  // namespace fl::ui
