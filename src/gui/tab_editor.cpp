#include "gui/tab_editor.h"

#include <QKeyEvent>
#include <QMenu>
#include <QSettings>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

#include "app/alike.h"
#include "guitar/fingering.h"
#include "gui/controller.h"
#include "gui/icons.h"

namespace fl::ui {

TabEditor::TabEditor(Controller* c, QObject* parent) : QObject(parent), c_(c) {
    showAlike_ = QSettings().value("editor/showAlike", false).toBool();
    // The positions follow the selected note and every edit (a fret change moves them).
    connect(c_, &Controller::selectionChanged, this, [this] {
        if (showPositions_) updateChoices();
        // Another selection ends an alike group (an edit keeps the ids, so it lasts through edits).
        if (!alikeGroups_.empty() && alikeIds(alikeGroups_) != c_->selection()) alikeGroups_.clear();
        refreshAlike(true);
    });
    connect(c_, &Controller::projectChanged, this, [this] {
        if (showPositions_) updateChoices();
        refreshAlike(false);
    });
}

void TabEditor::selectAlike() {
    const IdSet sel = c_->selection();
    if (sel.empty()) {
        emit hint(tr("Select a note or a few notes first - Ctrl+Shift+A then selects every bar with the same notes"));
        return;
    }
    auto groups = findAlike(c_->project(), sel);
    if (groups.size() <= 1) {
        emit hint(tr("No other bar has these notes at the same place in the bar"));
        return;
    }
    std::string primary = c_->primaryNote();
    c_->select(alikeIds(groups), primary);
    alikeGroups_ = std::move(groups);  // after select(): the selection now is the group
    refreshAlike(false);
    emit hint(tr("%1 places alike selected - a technique, a fret you type or Ctrl+Up/Down changes them all")
                  .arg(alikeGroups_.size()));
}

void TabEditor::setShowAlike(bool on) {
    if (on == showAlike_) return;
    showAlike_ = on;
    QSettings().setValue("editor/showAlike", on);
    refreshAlike(on);
}

void TabEditor::refreshAlike(bool announce) {
    IdSet shown;
    if (showAlike_ && !c_->selection().empty()) {
        const auto groups = findAlike(c_->project(), c_->selection());
        shown = alikeIds(groups);
        for (const auto& id : c_->selection()) shown.erase(id);
        if (announce && groups.size() > 1)
            emit hint(tr("%1 more places alike are outlined - Ctrl+Shift+A selects them").arg(groups.size() - 1));
    }
    if (shown == alikeShown_) return;
    alikeShown_ = std::move(shown);
    emit alikeChanged();
}

std::vector<std::string> TabEditor::primaryRole() const {
    const std::string& id = c_->primaryNote();
    if (id.empty()) return {};
    return alikeGroups_.empty() ? std::vector<std::string>{id} : sameRole(alikeGroups_, id);
}

void TabEditor::setShowPositions(bool on) {
    if (on == showPositions_) return;
    showPositions_ = on;
    updateChoices();
    if (on && choices_.empty())
        emit hint(c_->selection().size() == 1 ? tr("This note can only be played where it is")
                                              : tr("Select one note: the other strings it can be played on show in the tab"));
    else if (on)
        emit hint(tr("Click a position to move the note there - A or Esc hides them"));
}

void TabEditor::updateChoices() {
    choices_.clear();
    choicesNote_.clear();
    const TabNote* n = c_->primaryTabNote();
    if (showPositions_ && n && c_->selection().size() == 1) {
        const Project& p = c_->project();
        choicesNote_ = n->id;
        for (const AlternativePosition& a : alternativesForNote(p.notes, noteIndex(p, n->id), p.instrument,
                                                                weightsFor(p.settings.fingering, p.settings.targetPosition)))
            if (!(a.position == n->position)) choices_.push_back({a.position, a.costDelta, a.optimal});
    }
    emit positionsChanged();
}

void TabEditor::choosePosition(const FretPosition& pos) {
    if (choicesNote_.empty()) return;
    const std::string id = choicesNote_;
    c_->edit(tr("Change position"), [&](Project& p) { setPosition(p, id, pos); });
    emit hint(tr("Now on string %1, fret %2 (locked) - Ctrl+Z puts it back").arg(pos.string).arg(pos.fret));
}

void TabEditor::setCaret(Tick t, int string) {
    caretTick_ = std::max<Tick>(0, t);
    caretString_ = std::clamp(string, 1, c_->project().instrument.stringCount());
    digitBuffer_.clear();
    emit caretChanged();
}

void TabEditor::selectNote(const std::string& id, bool add, bool toggle) {
    IdSet ids = (add || toggle) ? c_->selection() : IdSet{};
    std::string primary = id;
    if (toggle && ids.count(id)) {
        ids.erase(id);
        primary = ids.empty() ? std::string() : *ids.begin();
    } else {
        ids.insert(id);
    }
    c_->select(ids, primary);
    if (const TabNote* n = findNote(c_->project(), primary)) {
        caretTick_ = n->startTick;
        caretString_ = n->position.string;
        if (!c_->isPlaying()) c_->seek(c_->project().tempoMap.ticksToSeconds(static_cast<double>(n->startTick)));
        emit ensureVisible(n->startTick);
    }
    emit caretChanged();
}

void TabEditor::moveSelectionInTime(int direction) {
    const auto& notes = c_->project().notes;  // sorted by tick, then string
    if (notes.empty()) return;
    const TabNote* cur = c_->primaryTabNote();
    if (!cur) {
        const TabNote* best = nullptr;
        for (const TabNote& n : notes) {
            if (!isVisible(c_->project(), n)) continue;
            if (direction > 0 && n.startTick >= caretTick_) {
                best = &n;
                break;
            }
            if (direction < 0 && n.startTick <= caretTick_) best = &n;
        }
        if (best) selectNote(best->id, false, false);
        return;
    }
    const size_t i = noteIndex(c_->project(), cur->id);
    if (direction > 0) {
        for (size_t k = i + 1; k < notes.size(); ++k)
            if (notes[k].startTick > cur->startTick && isVisible(c_->project(), notes[k])) {
                selectNote(notes[k].id, false, false);
                return;
            }
    } else {
        for (size_t k = i; k-- > 0;)
            if (notes[k].startTick < cur->startTick && isVisible(c_->project(), notes[k])) {
                const Tick t = notes[k].startTick;
                const TabNote* best = &notes[k];
                for (size_t q = k + 1; q-- > 0 && notes[q].startTick == t;)
                    if (std::abs(notes[q].position.string - cur->position.string) <
                        std::abs(best->position.string - cur->position.string))
                        best = &notes[q];
                selectNote(best->id, false, false);
                return;
            }
    }
}

void TabEditor::moveVertical(int direction) {
    const int strings = c_->project().instrument.stringCount();
    const TabNote* cur = c_->primaryTabNote();
    const Tick t = cur ? cur->startTick : caretTick_;
    const int from = cur ? cur->position.string : caretString_;
    const int to = std::clamp(from + direction, 1, strings);
    for (const TabNote& n : c_->project().notes)
        if (n.startTick == t && n.position.string == to && isVisible(c_->project(), n)) {
            selectNote(n.id, false, false);
            return;
        }
    c_->clearSelection();
    caretTick_ = t;
    caretString_ = to;
    emit caretChanged();
}

void TabEditor::editSelection(const QString& label, const std::function<void(Project&, const IdSet&)>& fn) {
    const IdSet ids = c_->selection();
    if (ids.empty()) {
        emit hint(tr("Select one or more notes first"));
        return;
    }
    c_->edit(label, [&](Project& p) { fn(p, ids); });
}

Tick TabEditor::newNoteLength() const {
    if (lastLength_ > 0) return lastLength_;
    return std::max(gridTicks(c_->project().settings.grid), kPPQ / 4);
}

QString TabEditor::lengthName(Tick t) {
    const std::pair<Tick, const char*> names[] = {
        {4 * kPPQ, QT_TR_NOOP("whole")},          {3 * kPPQ, QT_TR_NOOP("dotted half")},
        {2 * kPPQ, QT_TR_NOOP("half")},           {kPPQ * 3 / 2, QT_TR_NOOP("dotted quarter")},
        {kPPQ, QT_TR_NOOP("quarter")},            {kPPQ * 3 / 4, QT_TR_NOOP("dotted eighth")},
        {kPPQ / 2, QT_TR_NOOP("eighth")},         {kPPQ / 3, QT_TR_NOOP("eighth triplet")},
        {kPPQ / 4, QT_TR_NOOP("sixteenth")},      {kPPQ / 6, QT_TR_NOOP("sixteenth triplet")},
        {kPPQ / 8, QT_TR_NOOP("thirty-second")}};
    for (const auto& [ticks, name] : names)
        if (ticks == t) return tr(name);
    return tr("%1 beats").arg(static_cast<double>(t) / kPPQ, 0, 'g', 3);
}

void TabEditor::rememberLength() {
    if (const TabNote* n = c_->primaryTabNote(); n && n->durationTicks > 0) lastLength_ = n->durationTicks;
}

void TabEditor::addNoteAt(Tick t, int string, int fret) {
    std::string id;
    const Tick dur = newNoteLength();
    if (c_->edit(tr("Add note"), [&](Project& p) { id = addNote(p, t, string, fret, dur); })) {
        c_->select({id}, id);
        emit hint(tr("Note added (%1, the last length you used) - type a fret number to change it").arg(lengthName(dur)));
    }
}

void TabEditor::stepSelection(int direction) {
    const IdSet ids = c_->selection();
    if (ids.empty()) return;
    const Tick grid = gridTicks(c_->project().settings.grid);
    Tick moved = 0;
    if (!c_->edit(ids.size() > 1 ? tr("Move notes") : tr("Move note"),
                  [&](Project& p) { moved = stepNotes(p, ids, direction, grid); }))
        return;
    if (moved == 0) {
        emit hint(tr("Already at the start"));
        return;
    }
    if (const TabNote* n = c_->primaryTabNote()) {
        caretTick_ = n->startTick;
        caretString_ = n->position.string;
        if (!c_->isPlaying()) c_->seek(c_->project().tempoMap.ticksToSeconds(static_cast<double>(n->startTick)));
        emit ensureVisible(n->startTick);
    }
    emit caretChanged();
}

void TabEditor::enterDigit(int digit) {
    const int maxFret = c_->project().instrument.maxRelativeFret();
    if (digitTimer_.isValid() && digitTimer_.elapsed() < 750 && !digitBuffer_.isEmpty() &&
        (digitBuffer_ + QString::number(digit)).toInt() <= maxFret && digitBuffer_.size() < 2)
        digitBuffer_ += QString::number(digit);
    else
        digitBuffer_ = QString::number(digit);
    digitTimer_.restart();
    const int fret = digitBuffer_.toInt();
    if (c_->primaryTabNote()) {
        const std::vector<std::string> ids = primaryRole();  // the same note in each alike place
        c_->edit(tr("Set fret %1").arg(fret), [&](Project& p) {
            for (const std::string& id : ids) setFret(p, id, fret);
        });
    } else {
        std::string id;
        const Tick dur = newNoteLength();
        if (c_->edit(tr("Add note"), [&](Project& p) { id = addNote(p, caretTick_, caretString_, fret, dur); }))
            c_->select({id}, id);
    }
    emit caretChanged();
}

void TabEditor::deleteSelection() {
    if (c_->selection().empty()) return;
    if (const TabNote* n = c_->primaryTabNote()) {
        caretTick_ = n->startTick;
        caretString_ = n->position.string;
    }
    editSelection(tr("Delete notes"), [](Project& p, const IdSet& ids) { deleteNotes(p, ids); });
    c_->clearSelection();
}

void TabEditor::splitSelection() {
    const TabNote* n = c_->primaryTabNote();
    if (!n) return;
    const std::string id = n->id;
    c_->edit(tr("Split note"), [&](Project& p) { splitNote(p, id); });
}

void TabEditor::mergeSelection() {
    editSelection(tr("Merge notes"), [](Project& p, const IdSet& ids) { mergeNotes(p, ids); });
}

void TabEditor::toggleLock() {
    const TabNote* n = c_->primaryTabNote();
    if (!n) return;
    const bool lock = !n->locked;
    editSelection(lock ? tr("Lock position") : tr("Unlock position"),
                  [lock](Project& p, const IdSet& ids) { setLocked(p, ids, lock); });
}

void TabEditor::selectAll() {
    IdSet all;
    for (const TabNote& n : c_->project().notes)
        if (isVisible(c_->project(), n)) all.insert(n.id);
    c_->select(all, c_->primaryNote().empty() && !all.empty() ? *all.begin() : c_->primaryNote());
}

void TabEditor::cut() {
    c_->copySelection();
    deleteSelection();
}

void TabEditor::paste() {
    const TabNote* n = c_->primaryTabNote();
    c_->paste(n ? n->endTick() : caretTick_);
}

void TabEditor::duplicateSelection() {
    const IdSet ids = c_->selection();
    if (ids.empty()) {
        emit hint(tr("Select one or more notes first"));
        return;
    }
    const Tick offset = duplicateOffset(c_->project(), ids);
    std::vector<std::string> copies;
    if (!c_->edit(ids.size() > 1 ? tr("Duplicate notes") : tr("Duplicate note"),
                  [&](Project& p) { copies = duplicateNotes(p, ids, offset); }) ||
        copies.empty())
        return;
    c_->select(IdSet(copies.begin(), copies.end()), copies.front());
    if (const TabNote* n = findNote(c_->project(), copies.front())) {
        caretTick_ = n->startTick;
        caretString_ = n->position.string;
        emit ensureVisible(n->startTick);
    }
    emit caretChanged();
}

void TabEditor::setTechnique(Technique t) {
    static const char* names[] = {"Clear technique", "Hammer-on / pull-off", "Hammer-on / pull-off", "Slide", "Bend",
                                  "Natural harmonic"};
    const auto groups = alikeGroups_;  // after Select Alike: runs count within each place
    editSelection(tr(names[static_cast<int>(t)]), [t, groups](Project& p, const IdSet& ids) {
        if (groups.empty()) fl::setTechnique(p, ids, t);
        else fl::setTechnique(p, groups, t);
    });
}

void TabEditor::toggleMute() {
    bool muted = false;
    editSelection(tr("Mute notes"), [&muted](Project& p, const IdSet& ids) { muted = fl::toggleMuted(p, ids); });
    if (!c_->selection().empty()) emit hint(muted ? tr("Muted - grey notes are not played or exported (M again to unmute)") : tr("Unmuted"));
}

void TabEditor::toggleLetRing() {
    editSelection(tr("Let ring"), [](Project& p, const IdSet& ids) { fl::toggleLetRing(p, ids); });
}

void TabEditor::setDuration(Tick ticks) {
    editSelection(tr("Set duration"), [ticks](Project& p, const IdSet& ids) { setDurationTicks(p, ids, ticks); });
    rememberLength();
}

void TabEditor::scaleLength(const QString& label, double factor) {
    editSelection(label, [factor](Project& p, const IdSet& ids) { scaleDuration(p, ids, factor); });
    rememberLength();
}

void TabEditor::legato() {
    // Only the selected notes (Description.md "Runde 14"): nothing selected does nothing.
    const IdSet ids = c_->selection();
    if (ids.empty()) {
        emit hint(tr("Quick legato: select the notes first (Ctrl+drag or Ctrl+A)"));
        return;
    }
    int changed = 0;
    if (c_->edit(tr("Quick legato"), [&](Project& p) { changed = legatoNotes(p, ids); }))
        emit hint(tr("%n note(s) now last until the next one", nullptr, changed));
}

void TabEditor::escape() {
    digitBuffer_.clear();
    if (showPositions_) {  // first Esc: only the positions go
        setShowPositions(false);
        return;
    }
    if (!c_->selection().empty()) {
        c_->clearSelection();
    } else if (c_->loopRange()) {
        c_->setLoopRange(std::nullopt);
        emit hint(tr("Loop range removed"));
    }
    emit caretChanged();
}

bool TabEditor::velocityWheel(const TabNote* hit, QWheelEvent* e) {
    if (!hit || !(e->modifiers() & Qt::AltModifier)) return false;
    const double delta = e->angleDelta().y() != 0 ? e->angleDelta().y() : e->angleDelta().x();  // Alt: horizontal on Windows
    const double v = c_->nudgeVelocity(hit->id, delta / 120.0 * 0.05);
    if (v >= 0) emit hint(tr("Velocity %1 % - Alt+wheel over a note; over a selected note it changes the whole selection")
                              .arg(std::lround(v * 100)));
    return true;
}

bool TabEditor::handleKey(QKeyEvent* e) {
    const auto mods = e->modifiers();
    const bool ctrl = mods & Qt::ControlModifier, shift = mods & Qt::ShiftModifier, alt = mods & Qt::AltModifier;
    const int key = e->key();
    const Tick grid = gridTicks(c_->project().settings.grid);
    if (key >= Qt::Key_0 && key <= Qt::Key_9 && !ctrl && !alt) {
        enterDigit(key - Qt::Key_0);
        return true;
    }
    digitBuffer_.clear();
    switch (key) {
        case Qt::Key_Left:
        case Qt::Key_Right: {
            const int dir = key == Qt::Key_Right ? 1 : -1;
            if ((ctrl || alt) && !c_->selection().empty()) {
                stepSelection(dir);  // along the grid, as Ctrl+Up/Down moves between strings
            } else if (c_->selection().empty() && !ctrl) {
                caretTick_ = std::max<Tick>(0, caretTick_ + dir * grid);
                emit ensureVisible(caretTick_);
                emit caretChanged();
            } else {
                moveSelectionInTime(dir);
            }
            return true;
        }
        case Qt::Key_Up:
        case Qt::Key_Down: {
            const int dir = key == Qt::Key_Down ? 1 : -1;  // down = towards the low strings
            if (ctrl && c_->primaryTabNote()) {
                const std::vector<std::string> ids = primaryRole();
                c_->edit(tr("Move to another string"), [&](Project& p) {
                    for (const std::string& id : ids) moveToAdjacentString(p, id, dir);
                });
            } else if (shift && !c_->selection().empty()) {
                editSelection(tr("Transpose"), [&](Project& p, const IdSet& ids) { transpose(p, ids, -dir); });
            } else {
                moveVertical(dir);
            }
            return true;
        }
        case Qt::Key_Delete:
        case Qt::Key_Backspace: deleteSelection(); return true;
        case Qt::Key_Plus:
        case Qt::Key_Equal:
            if (ctrl) return false;
            scaleLength(tr("Longer"), 2.0);
            return true;
        case Qt::Key_Minus:
            if (ctrl) return false;
            scaleLength(tr("Shorter"), 0.5);
            return true;
        case Qt::Key_Period:
            scaleLength(tr("Dotted"), 1.5);
            return true;
        case Qt::Key_Home:
            if (!c_->project().notes.empty()) selectNote(c_->project().notes.front().id, false, false);
            return true;
        case Qt::Key_End:
            if (!c_->project().notes.empty()) selectNote(c_->project().notes.back().id, false, false);
            return true;
        case Qt::Key_Escape: escape(); return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (const TabNote* n = c_->primaryTabNote()) {
                c_->seek(c_->project().tempoMap.ticksToSeconds(static_cast<double>(n->startTick)));
                c_->play();
            }
            return true;
        case Qt::Key_Slash: setTechnique(Technique::Slide); return true;
        default: break;
    }
    if (ctrl || alt) return false;
    switch (key) {
        case Qt::Key_S: splitSelection(); return true;
        case Qt::Key_J: mergeSelection(); return true;
        case Qt::Key_L: toggleLock(); return true;
        case Qt::Key_H:
        case Qt::Key_P: setTechnique(Technique::HammerOn); return true;
        case Qt::Key_B: setTechnique(Technique::Bend); return true;
        case Qt::Key_N: setTechnique(Technique::Harmonic); return true;
        case Qt::Key_R: toggleLetRing(); return true;
        case Qt::Key_M: toggleMute(); return true;
        case Qt::Key_A: setShowPositions(!showPositions_); return true;
        default: return false;
    }
}

void TabEditor::fillContextMenu(QMenu& m, const TabNote* hit) {
    const TabNote* n = c_->primaryTabNote();
    if (n && hit) {
        const Project& proj = c_->project();
        QMenu* alts = m.addMenu(tr("Play on another string"));
        const size_t idx = noteIndex(proj, n->id);
        const auto options = alternativesForNote(proj.notes, idx, proj.instrument,
                                                 weightsFor(proj.settings.fingering, proj.settings.targetPosition));
        for (const auto& a : options) {
            const QString text = QString("String %1, fret %2   %3")
                                     .arg(a.position.string)
                                     .arg(a.position.fret)
                                     .arg(a.optimal ? tr("(optimal)") : QString("+%1").arg(a.costDelta, 0, 'f', 2));
            QAction* act = alts->addAction(text);
            act->setCheckable(true);
            act->setChecked(a.position == n->position);
            const std::string id = n->id;
            const FretPosition pos = a.position;
            connect(act, &QAction::triggered, this,
                    [this, id, pos] { c_->edit(tr("Change position"), [&](Project& p) { setPosition(p, id, pos); }); });
        }
        alts->setEnabled(!options.empty());
        QMenu* tech = m.addMenu(tr("Technique"));
        tech->addAction(icon("hammer"), tr("Hammer-on / pull-off\tH"), this, [this] { setTechnique(Technique::HammerOn); });
        tech->addAction(icon("slide"), tr("Slide\t/"), this, [this] { setTechnique(Technique::Slide); });
        tech->addAction(icon("bend"), tr("Bend\tB"), this, [this] { setTechnique(Technique::Bend); });
        tech->addAction(icon("harmonic"), tr("Natural harmonic\tN"), this, [this] { setTechnique(Technique::Harmonic); });
        tech->addAction(icon("letring"), tr("Let ring\tR"), this, [this] { toggleLetRing(); });
        tech->addSeparator();
        tech->addAction(tr("Plain note"), this, [this] { setTechnique(Technique::None); });
        QMenu* dur = m.addMenu(tr("Duration"));
        const std::pair<QString, Tick> values[] = {{tr("Whole"), 4 * kPPQ},     {tr("Half"), 2 * kPPQ},
                                                   {tr("Quarter"), kPPQ},       {tr("Eighth"), kPPQ / 2},
                                                   {tr("Sixteenth"), kPPQ / 4}, {tr("Dotted quarter"), kPPQ * 3 / 2},
                                                   {tr("Eighth triplet"), kPPQ / 3}};
        for (const auto& [label, ticks] : values) {
            const Tick t = ticks;
            dur->addAction(label, this, [this, t] { setDuration(t); });
        }
        m.addAction(tr("Transpose +1 semitone\tShift+Up"), this, [this] {
            editSelection(tr("Transpose"), [](Project& p, const IdSet& ids) { transpose(p, ids, 1); });
        });
        m.addAction(tr("Transpose -1 semitone\tShift+Down"), this, [this] {
            editSelection(tr("Transpose"), [](Project& p, const IdSet& ids) { transpose(p, ids, -1); });
        });
        m.addAction(tr("Octave up"), this, [this] {
            editSelection(tr("Octave up"), [](Project& p, const IdSet& ids) { transpose(p, ids, 12); });
        });
        m.addAction(tr("Octave down"), this, [this] {
            editSelection(tr("Octave down"), [](Project& p, const IdSet& ids) { transpose(p, ids, -12); });
        });
        m.addSeparator();
        m.addAction(n->locked ? tr("Unlock position\tL") : tr("Lock position\tL"), this, [this] { toggleLock(); });
        m.addAction(n->muted ? tr("Unmute\tM") : tr("Mute\tM"), this, [this] { toggleMute(); });
        m.addAction(tr("Split\tS"), this, [this] { splitSelection(); });
        QAction* merge = m.addAction(tr("Merge\tJ"), this, [this] { mergeSelection(); });
        merge->setEnabled(c_->selection().size() >= 2);
        m.addSeparator();
        m.addAction(icon("alike"), tr("Select Alike\tCtrl+Shift+A"), this, [this] { selectAlike(); });
        QAction* show = m.addAction(tr("Highlight Alike"), this, [this](bool on) { setShowAlike(on); });
        show->setCheckable(true);
        show->setChecked(showAlike_);
        m.addSeparator();
        m.addAction(tr("Copy\tCtrl+C"), this, [this] { c_->copySelection(); });
        m.addAction(tr("Cut\tCtrl+X"), this, [this] { cut(); });
        m.addAction(tr("Duplicate\tCtrl+D"), this, [this] { duplicateSelection(); });
        m.addAction(tr("Delete\tDel"), this, [this] { deleteSelection(); });
        m.addSeparator();
        const Tick start = n->startTick;
        m.addAction(tr("Play from here\tEnter"), this, [this, start] {
            c_->seek(c_->project().tempoMap.ticksToSeconds(static_cast<double>(start)));
            c_->play();
        });
    } else {
        const Tick t = caretTick_;
        const int s = caretString_;
        m.addAction(tr("Add note here (string %1)").arg(s), this, [this, t, s] { addNoteAt(t, s); });
        QAction* paste = m.addAction(tr("Paste here\tCtrl+V"), this, [this, t] { c_->paste(t); });
        paste->setEnabled(c_->canPaste());
        m.addAction(tr("Play from here"), this, [this, t] {
            c_->seek(c_->project().tempoMap.ticksToSeconds(static_cast<double>(t)));
            c_->play();
        });
        m.addSeparator();
        m.addAction(tr("Select all\tCtrl+A"), this, [this] { selectAll(); });
        if (c_->loopRange()) m.addAction(tr("Remove loop range\tEsc"), this, [this] { c_->setLoopRange(std::nullopt); });
    }
}

}  // namespace fl::ui
