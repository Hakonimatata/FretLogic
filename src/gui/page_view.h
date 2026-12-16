#pragma once
// "Page" view of the tab editor: the tablature engraved on A4 pages exactly as
// it will be printed (same layout code as the PDF export), stacked vertically in
// a scroll area. Notes can be selected and edited here like in the timeline view.

#include <QWidget>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "app/editing.h"
#include "core/notes.h"

namespace fl {
class TabLayout;
}

namespace fl::ui {

// How the tab is laid out on the pages, shared by the page view and the PDF export (one set
// of settings, so the page shows what will be printed).
struct PageLayoutSettings {
    bool condenseRepeats = false;  // Compact: repeated passages written once between repeat signs
    // Compact: a section that comes back later (0 written out, 1 marked "= bars 9-12", 2 "play bars 9-12").
    int earlierSections = 1;
    int barsPerRow = 0;            // 0 = as many as fit
    bool rhythm = true;            // note values under the staff
    static PageLayoutSettings load();
    void save() const;
};

class Controller;
class TabEditor;

class PageView : public QWidget {
    Q_OBJECT
public:
    PageView(Controller* c, TabEditor* editor, QWidget* parent = nullptr);
    ~PageView() override;

    void setPaper(bool paper);  // white paper (default) or a dark page
    bool paper() const { return paper_; }
    void setZoom(double percent);  // 100 % = real size on a 96 dpi screen
    double zoom() const { return zoomPercent_; }
    void fitWidth(int viewportWidth);
    void relayout();  // after the page layout settings changed
    QString compactSummary() const;  // "61 bars -> 47 printed ..." for the status bar
    // For the smoke tests: the layout shown, where a note is drawn (empty when it is not) and
    // where an "almost repeats" tag is.
    const TabLayout* layout() const { return layout_.get(); }
    QRectF noteRect(const std::string& id) const;
    QRectF alikeTagRect(size_t tag) const { return tagRect(tag); }
    void setFollowPlayhead(bool on) { follow_ = on; }
    // The shown positions of the selected note (TabEditor::showPositions), in widget
    // coordinates: a fret number on each other string it can be played on.
    struct PositionBox {
        QRectF rect;
        FretPosition position;
        double cost = 0.0;
        bool easiest = false;
    };
    std::vector<PositionBox> positionBoxes() const;
    QSize sizeHint() const override;

signals:
    void hint(const QString& text);
    void requestVisible(const QRect& rect);  // the scroll area should show this rectangle
    void zoomChanged(double percent);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void focusInEvent(QFocusEvent*) override;
    void focusOutEvent(QFocusEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    double pxPerMm() const;
    QRectF pageRect(int page) const;  // widget coordinates
    int pageAt(QPointF pos, QPointF* mm) const;
    QPointF toWidget(int page, double xMm, double yMm) const;
    const TabNote* noteAt(QPointF pos) const;  // returns the project's note
    std::optional<std::pair<Tick, int>> caretAt(QPointF pos) const;
    bool playheadHit(QPointF pos) const;
    QRectF noteRectWidget(size_t box) const;
    int noteBoxOf(const std::string& id) const;  // the box a note is drawn in, or -1
    int positionAt(QPointF pos) const;           // index into positionBoxes(), or -1
    void paintPositions(QPainter& p, const QColor& paper);
    // Compact: the "almost repeats" tags over bars (TabLayout::alikeTags), in widget coordinates.
    QRectF tagRect(size_t tag) const;
    int tagAt(QPointF pos) const;
    void showTagMenu(size_t tag, QPoint globalPos);
    void rebuild();
    void showTick(Tick t);

    Controller* c_;
    TabEditor* ed_;
    std::unique_ptr<TabLayout> layout_;
    bool paper_ = true;
    bool follow_ = true;
    double zoomPercent_ = 100.0;
    int lastPlayPage_ = -1;
    double lastPlayTop_ = -1;
    QRect lastSysRect_;  // the system the playhead was drawn in (partial repaints while playing)

    enum class Drag { None, Rubber, Playhead };
    Drag drag_ = Drag::None;
    QPointF pressPos_;
    QRectF rubber_;
    IdSet rubberBase_;        // the selection when a Ctrl/Shift rectangle started
    std::string toggleNote_;  // Ctrl+press on a note: toggled on release unless a rectangle is dragged
    std::optional<std::pair<Tick, int>> hover_;  // where a click would put the caret
    int hoverPosition_ = -1;
    int hoverTag_ = -1;  // the tag under the mouse: the notes that differ light up
    Tick liveEnd_ = 0;   // > 0 while a take is recorded: the bars reach this far
    // Grows the page while a take is recorded (and shrinks it once the take is transcribed);
    // true when it rebuilt the layout.
    bool followLiveTake();
    QRect pillRect() const;  // the "Transcribing" pill, at the top of what you see
    QPointF pillCenter() const;
    QRect lastPill_;
};

}  // namespace fl::ui
