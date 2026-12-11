#pragma once
// The project bar: the top row of the editor column, above the transport bar. It holds what
// used to be the left panel, as small buttons that each open a popup with their settings:
// the song (title, file), transcription, tuning & capo, tempo & grid, fingering and note
// confidence. Then the timeline's audio tools (import, split, Analyze, which follows the
// selection), and at the right undo, redo and Export. In a narrow window the buttons show
// only their icons (their text is in the tooltip).

#include <QFrame>
#include <QList>

class QAction;
class QHBoxLayout;
class QToolButton;

namespace fl::ui {

class Controller;
class ProjectPanel;

// A popup (closes on a click outside) holding one settings page under the button that
// opened it. It follows the page's size, so a section folding open grows it.
class SettingsPopup : public QFrame {
    Q_OBJECT
public:
    SettingsPopup(QWidget* page, QToolButton* anchor);
    void popup();  // under the anchor (or alignTo), kept on screen; fades in (View > Animations)
    void setAlignTo(QWidget* w) { alignTo_ = w; }  // open under this widget instead of the anchor

signals:
    void closed();

protected:
    void hideEvent(QHideEvent* e) override;

private:
    QToolButton* anchor_;
    QWidget* alignTo_ = nullptr;
};

class ProjectBar : public QFrame {
    Q_OBJECT
public:
    explicit ProjectBar(Controller* c, QWidget* parent = nullptr);
    // The window's own buttons at the right end: `trailing` (undo, redo, Export), then the
    // sound panel's, next to the edge it slides in from.
    void addWindowButtons(QAction* panel, const QList<QWidget*>& trailing);
    // The settings buttons by icon name ("song", "transcribe", "tuning", "tempo", "fingering",
    // "confidence"), for the smoke tests.
    QToolButton* settingsButton(const QString& icon) const;
    SettingsPopup* popupOf(QToolButton* b) const;
    bool compact() const { return compact_; }

signals:
    void importRequested();  // the Import button (the window owns the file dialog)

protected:
    void resizeEvent(QResizeEvent* e) override;

private:
    QToolButton* addSettings(const QString& icon, const QString& text, const QString& tip, QWidget* page);
    void makeCompactable(QToolButton* b);
    void updateCompact();
    void refresh();
    Controller* c_;
    QHBoxLayout* layout_;
    ProjectPanel* settings_;
    QList<QToolButton*> settingsButtons_;
    QList<SettingsPopup*> popups_;
    QToolButton *song_, *tuning_, *split_, *analyze_, *analyzeMenu_;
    QList<QToolButton*> compactables_;
    bool compact_ = false;
};

}  // namespace fl::ui
