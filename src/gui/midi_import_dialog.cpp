#include "gui/midi_import_dialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "core/pitch.h"

namespace fl::ui {

QString gmFamily(int program) {
    static const char* names[16] = {"Piano",  "Chromatic percussion", "Organ",      "Guitar",
                                    "Bass",   "Strings",              "Ensemble",   "Brass",
                                    "Reed",   "Pipe",                 "Synth lead", "Synth pad",
                                    "Synth effects", "Ethnic",        "Percussive", "Sound effects"};
    if (program < 0 || program > 127) return {};
    return QString::fromLatin1(names[program / 8]);
}

MidiImportDialog::MidiImportDialog(const MidiSong& song, const QString& fileName, const Instrument& instrument,
                                   bool projectHasNotes, bool projectHasAudio, Tick addAtTick, int addAtBar,
                                   QWidget* parent)
    : QDialog(parent), song_(song), addAtTick_(addAtTick) {
    setWindowTitle(tr("Import MIDI"));
    auto* v = new QVBoxLayout(this);

    const TempoMap map = song.tempoMap();
    const double lengthS = map.ticksToSeconds(static_cast<double>(song.endTick()));
    const int secs = static_cast<int>(std::lround(lengthS));
    const QString meter = QString::fromStdString(song.timeSignature.toString());
    const QString bpm = song.tempos.size() > 1 ? tr("%1 BPM (changes)").arg(std::lround(song.bpmAtStart()))
                                               : tr("%1 BPM").arg(std::lround(song.bpmAtStart()));
    auto* head = new QLabel(tr("<b>%1</b><br>%2 · %3 · %4:%5")
                                .arg(fileName.toHtmlEscaped(), bpm, meter)
                                .arg(secs / 60)
                                .arg(secs % 60, 2, 10, QLatin1Char('0')));
    v->addWidget(head);

    auto* tracksBox = new QGroupBox(tr("Tracks"));
    auto* tv = new QVBoxLayout(tracksBox);
    tracks_ = new QListWidget;
    tracks_->setMinimumWidth(420);
    const int lo = instrument.lowestPitch(), hi = instrument.highestPitch();
    for (size_t i = 0; i < song.tracks.size(); ++i) {
        const MidiTrack& t = song.tracks[i];
        if (t.noteCount == 0) continue;
        QString name = QString::fromStdString(t.name);
        if (name.isEmpty()) name = tr("Track %1").arg(i + 1);
        QStringList parts{name};
        QString kind = t.drums ? tr("Drums") : gmFamily(t.program);
        if (!t.instrument.empty() && t.instrument != t.name) kind = QString::fromStdString(t.instrument);
        if (!kind.isEmpty() && kind.compare(name, Qt::CaseInsensitive) != 0) parts << kind;
        parts << tr("%n note(s)", nullptr, t.noteCount);
        parts << QString::fromStdString(noteName(t.lowPitch) + "–" + noteName(t.highPitch));
        auto* item = new QListWidgetItem(parts.join(QStringLiteral(" · ")), tracks_);
        item->setData(Qt::UserRole, static_cast<int>(i));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(t.drums ? Qt::Unchecked : Qt::Checked);
        if (!t.drums && (t.lowPitch < lo || t.highPitch > hi))
            item->setToolTip(tr("Some notes are outside the guitar's range (%1–%2)")
                                 .arg(QString::fromStdString(noteName(lo)), QString::fromStdString(noteName(hi))));
        if (t.drums) item->setToolTip(tr("Drum notes are not pitches; left out unless you tick the track"));
    }
    tracks_->setFixedHeight(std::clamp(tracks_->count() * 24 + 10, 58, 240));
    tv->addWidget(tracks_);
    v->addWidget(tracksBox);

    auto* placeBox = new QGroupBox(tr("Into the tab"));
    auto* pv = new QVBoxLayout(placeBox);
    replace_ = new QRadioButton(tr("Replace the tab's notes"));
    add_ = new QRadioButton(tr("Add at bar %1 (the playhead), keep the tab's notes").arg(addAtBar));
    (projectHasNotes ? add_ : replace_)->setChecked(true);
    tempo_ = new QCheckBox(tr("Use the file's tempo and time signature (%1, %2)").arg(bpm, meter));
    tempo_->setChecked(!projectHasAudio);
    tempo_->setToolTip(projectHasAudio
                           ? tr("Off: the notes follow the recording's beats. On: the bars no longer line up "
                                "with the recording.")
                           : tr("Bars and tempo as in the MIDI file"));
    fold_ = new QCheckBox(tr("Move notes outside the guitar's range by octaves (else leave them out)"));
    fold_->setChecked(true);
    pv->addWidget(replace_);
    pv->addWidget(add_);
    pv->addSpacing(4);
    pv->addWidget(tempo_);
    pv->addWidget(fold_);
    auto* note = new QLabel(tr("Chords with more notes than strings keep their top, bottom and loudest notes. "
                               "The tab finds the strings and frets; a MIDI file exported by FretLogic keeps "
                               "its own."));
    note->setWordWrap(true);
    note->setObjectName("muted");
    pv->addWidget(note);
    v->addWidget(placeBox);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    ok_ = bb->button(QDialogButtonBox::Ok);
    ok_->setText(tr("Import"));
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(bb);

    connect(tracks_, &QListWidget::itemChanged, this, [this] { updateState(); });
    connect(replace_, &QRadioButton::toggled, this, [this] { updateState(); });
    updateState();
}

void MidiImportDialog::updateState() {
    int checked = 0, notes = 0;
    for (int i = 0; i < tracks_->count(); ++i) {
        const QListWidgetItem* item = tracks_->item(i);
        if (item->checkState() != Qt::Checked) continue;
        ++checked;
        notes += song_.tracks[static_cast<size_t>(item->data(Qt::UserRole).toInt())].noteCount;
    }
    ok_->setEnabled(checked > 0);
    ok_->setToolTip(checked ? tr("%n note(s)", nullptr, notes) : tr("Tick at least one track"));
    tempo_->setEnabled(replace_->isChecked());
}

MidiImportOptions MidiImportDialog::options() const {
    MidiImportOptions o;
    for (int i = 0; i < tracks_->count(); ++i) {
        const QListWidgetItem* item = tracks_->item(i);
        if (item->checkState() == Qt::Checked) o.tracks.insert(item->data(Qt::UserRole).toInt());
    }
    o.replace = replace_->isChecked();
    o.atTick = o.replace ? 0 : addAtTick_;
    o.useTempo = o.replace && tempo_->isChecked();
    o.foldOctaves = fold_->isChecked();
    return o;
}

}  // namespace fl::ui
