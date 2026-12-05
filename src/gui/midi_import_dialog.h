#pragma once
// File > Import MIDI…: choose the tracks of a MIDI file and how they go into the tab.

#include <QDialog>

#include "app/midi_import.h"

class QCheckBox;
class QListWidget;
class QRadioButton;
class QPushButton;

namespace fl::ui {

class MidiImportDialog : public QDialog {
    Q_OBJECT
public:
    // addAtTick / addAtBar: where "Add" puts the file (the playhead's bar).
    MidiImportDialog(const MidiSong& song, const QString& fileName, const Instrument& instrument, bool projectHasNotes,
                     bool projectHasAudio, Tick addAtTick, int addAtBar, QWidget* parent = nullptr);
    MidiImportOptions options() const;

private:
    void updateState();
    const MidiSong& song_;
    Tick addAtTick_;
    QListWidget* tracks_;
    QRadioButton *replace_, *add_;
    QCheckBox *tempo_, *fold_;
    QPushButton* ok_;
};

// GM program family (0-127 -> "Piano", "Guitar", ...).
QString gmFamily(int program);

}  // namespace fl::ui
