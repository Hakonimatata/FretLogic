#pragma once
// "Page" view of the tab editor: the tablature engraved on A4 pages exactly as
// it will be printed (same layout code as the PDF export), stacked vertically in
// a scroll area. Notes can be selected and edited here like in the timeline view.

#include <QWidget>
#include <memory>
#include <optional>
#include <utility>

#include "app/editing.h"
#include "core/notes.h"

namespace fl {
class TabLayout;
}

namespace fl::ui {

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
    void setFollowPlayhead(bool on) { follow_ = on; }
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
};

}  // namespace fl::ui
