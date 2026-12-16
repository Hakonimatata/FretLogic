#include "gui/theme.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QSettings>
#include <QSlider>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QWidget>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <dwmapi.h>
#endif
#include <algorithm>
#include <functional>
#include <vector>

#include "gui/icons.h"
#include "gui/motion.h"

namespace fl::ui {

// ------------------------------------------------------------------ themes

namespace {

// New users (no saved choice) get Rosewood.
const QString kDefaultTheme = QStringLiteral("Rosewood");

Palette& current() {
    static Palette p = themePalette(kDefaultTheme);
    return p;
}

// Each theme remembers its own accent: ui/accent/<theme name> = #rrggbb (none: the theme's own).
QString accentKey(const QString& theme) { return QStringLiteral("ui/accent/") + theme; }

}  // namespace

const Palette& colors() { return current(); }

QStringList themeNames() {
    QStringList names;
    for (const Palette& p : builtinThemes()) names << p.name;
    return names;
}

const Palette& themePalette(const QString& name) {
    const Palette* p = findTheme(name);
    return p ? *p : builtinThemes().front();
}

QColor savedAccent(const QString& themeName) {
    const QColor c(QSettings().value(accentKey(themePalette(themeName).name)).toString());
    return c.isValid() ? c : QColor();
}

Palette themeWithAccent(const QString& name) { return withAccent(themePalette(name), savedAccent(name)); }

ThemeNotifier& ThemeNotifier::instance() {
    static ThemeNotifier n;
    return n;
}

QFont uiFont(double pointSize, bool bold) {
    QFont f("Segoe UI");
    f.setPointSizeF(pointSize);
    f.setBold(bold);
    return f;
}

QFont tabFont(double pointSize) {
    QFont f("Segoe UI");
    f.setPointSizeF(pointSize);
    f.setWeight(QFont::DemiBold);
    return f;
}

namespace {
// Small indicator images (arrows, check mark) for the style sheet. Qt style sheets
// can only use image files, so they are drawn once per theme at 2x resolution into the
// cache directory; the style sheet scales them down, which keeps them sharp on HiDPI.
QString uiImageDir() {
    const Palette& c = colors();
    QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/ui-v3-" + c.name.toLower() + "-" + c.onAccent.name().mid(1);
    QDir().mkpath(dir);
    auto save = [&](const QString& name, const std::function<void(QPainter&)>& draw) {
        const QString file = dir + "/" + name;
        if (QFile::exists(file)) return;
        QPixmap px(20, 20);
        px.fill(Qt::transparent);
        QPainter p(&px);
        p.setRenderHint(QPainter::Antialiasing);
        draw(p);
        p.end();
        px.save(file, "PNG");
    };
    auto chevron = [](QPainter& p, const QColor& col, bool up) {
        p.setPen(QPen(col, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const double y0 = up ? 13 : 7, y1 = up ? 7 : 13;
        p.drawPolyline(QPolygonF({{5, y0}, {10, y1}, {15, y0}}));
    };
    save("down.png", [&](QPainter& p) { chevron(p, c.textMuted, false); });
    save("down-hover.png", [&](QPainter& p) { chevron(p, c.text, false); });
    save("down-disabled.png", [&](QPainter& p) { chevron(p, c.textFaint, false); });
    save("up.png", [&](QPainter& p) { chevron(p, c.textMuted, true); });
    save("up-disabled.png", [&](QPainter& p) { chevron(p, c.textFaint, true); });
    save("check.png", [&](QPainter& p) {
        p.setPen(QPen(c.onAccent, 2.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF({{4.5, 10.5}, {8.5, 14.5}, {15.5, 6}}));
    });
    return dir;
}

QString rgba(const QColor& c, int alpha) {
    return QString("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(alpha);
}

// Scrolling a panel must never change a value by accident: combo boxes, spin boxes
// and sliders take the mouse wheel only once they have keyboard focus (clicked or
// tabbed to). Otherwise the wheel event goes on to the scroll area around them.
class WheelGuard : public QObject {
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* obj, QEvent* e) override {
        if (e->type() == QEvent::Polish) {
            if (auto* w = valueWidget(obj); w && w->focusPolicy() == Qt::WheelFocus) w->setFocusPolicy(Qt::StrongFocus);
        } else if (e->type() == QEvent::Wheel) {
            if (QWidget* w = valueWidget(obj); w && !w->hasFocus()) {
                e->ignore();  // not accepted: Qt passes it on to the parent (the scroll area)
                return true;
            }
        }
        return false;
    }

private:
    static QWidget* valueWidget(QObject* obj) {
        if (qobject_cast<QComboBox*>(obj) || qobject_cast<QAbstractSpinBox*>(obj) || qobject_cast<QSlider*>(obj))
            return static_cast<QWidget*>(obj);
        return nullptr;
    }
};

void applyCurrentTheme(QApplication& app) {
    const Palette& c = colors();
    app.setStyle(QStyleFactory::create("Fusion"));
    QPalette pal;
    pal.setColor(QPalette::Window, c.window);
    pal.setColor(QPalette::WindowText, c.text);
    pal.setColor(QPalette::Base, c.surface);
    pal.setColor(QPalette::AlternateBase, c.panel);
    pal.setColor(QPalette::Text, c.text);
    pal.setColor(QPalette::Button, c.raised);
    pal.setColor(QPalette::ButtonText, c.text);
    pal.setColor(QPalette::Highlight, c.accent);
    pal.setColor(QPalette::HighlightedText, c.onAccent);
    pal.setColor(QPalette::ToolTipBase, c.raised);
    pal.setColor(QPalette::ToolTipText, c.text);
    pal.setColor(QPalette::PlaceholderText, c.textFaint);
    pal.setColor(QPalette::Link, c.accent);
    pal.setColor(QPalette::Light, c.raisedHover);
    pal.setColor(QPalette::Mid, c.border);
    pal.setColor(QPalette::Dark, c.borderStrong);
    pal.setColor(QPalette::Disabled, QPalette::Text, c.textFaint);
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, c.textFaint);
    pal.setColor(QPalette::Disabled, QPalette::WindowText, c.textFaint);
    app.setPalette(pal);
    app.setFont(uiFont(9.0));

    QString qss = R"(
QMainWindow, QDialog { background: @window@; }
QMainWindow::separator { background: @window@; width: 4px; height: 4px; }
QMainWindow::separator:hover { background: @border@; }
QDockWidget { color: @muted@; font-weight: 600; }
QDockWidget::title { background: @panel@; padding: 8px 12px; border-bottom: 1px solid @border@; }
QDockWidget > QWidget { background: @panel@; }
QScrollArea#dockScroll { background: @panel@; }
QWidget#dockContent { background: @panel@; }
QFrame#soundSheet { background: @panel@; border-left: 1px solid @strong@; }
QFrame#card { background: @surface@; border: 1px solid @border@; border-radius: 8px; }
QFrame#card QLabel, QFrame#card QCheckBox { background: transparent; }
QMenuBar { background: @window@; color: @text@; border-bottom: 1px solid @border@; }
QMenuBar::item { padding: 5px 10px; background: transparent; border-radius: 4px; }
QMenuBar::item:selected { background: @raised@; }
QMenu { background: @raised@; color: @text@; border: 1px solid @strong@; padding: 4px; }
QMenu::item { padding: 6px 26px 6px 24px; border-radius: 4px; }
QMenu::item:selected { background: @hover@; }
QMenu::item:disabled { color: @faint@; }
QMenu::separator { height: 1px; background: @border@; margin: 4px 6px; }
QToolBar { background: @window@; border: none; border-bottom: 1px solid @border@; spacing: 3px; padding: 5px 8px; }
QToolBar::separator { background: @border@; width: 1px; margin: 5px 7px; }
QToolButton { color: @text@; background: transparent; border: 1px solid transparent; border-radius: 6px; padding: 4px 7px; }
QToolButton:hover { background: @raised@; border-color: @border@; }
QToolButton:pressed { background: @hover@; }
QToolButton:checked { background: @accent36@; border-color: @accent115@; color: @accent@; }
QToolButton:disabled { color: @faint@; }
QPushButton { color: @text@; background: @raised@; border: 1px solid @strong@; border-radius: 6px; padding: 5px 12px; min-height: 18px; }
QPushButton:hover { background: @hover@; border-color: @borderHover@; }
QPushButton:pressed { background: @surface@; }
QPushButton:checked { background: @hover@; border-color: @accent@; color: @accent@; }
QPushButton:disabled { color: @faint@; border-color: @border@; background: @surface@; }
QPushButton#primary { background: @accent@; color: @onAccent@; border: 1px solid @accent@; font-weight: 600; padding: 7px 12px; }
QPushButton#primary:hover { background: @accentHover@; border-color: @accentHover@; }
QPushButton#primary:pressed { background: @accentPressed@; }
QPushButton#primary:disabled { background: @raised@; color: @faint@; border-color: @border@; }
QPushButton#record { background: @record@; color: #ffffff; border: 1px solid @record@; font-weight: 600; }
QPushButton#record:hover { background: @recordHover@; border-color: @recordHover@; }
QPushButton#flat { background: transparent; border: none; text-align: left; padding: 3px 0px; color: @muted@; min-height: 0; }
QPushButton#flat:hover { color: @text@; }
QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox {
    background: @window@; color: @text@; border: 1px solid @strong@; border-radius: 6px; padding: 4px 8px; min-height: 18px;
    selection-background-color: @accent@; selection-color: @onAccent@; }
QLineEdit:hover, QSpinBox:hover, QDoubleSpinBox:hover, QComboBox:hover { border-color: @borderHover@; }
QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus, QComboBox:on { border-color: @accent@; }
QLineEdit:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled, QComboBox:disabled { color: @faint@; border-color: @border@; }
QComboBox { padding-right: 24px; }
QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: center right; border: none; width: 22px; }
QComboBox::down-arrow { image: url(@IMG@/down.png); width: 10px; height: 10px; }
QComboBox::down-arrow:hover, QComboBox::down-arrow:on { image: url(@IMG@/down-hover.png); }
QComboBox::down-arrow:disabled { image: url(@IMG@/down-disabled.png); }
QComboBox QAbstractItemView { background: @raised@; border: 1px solid @strong@; padding: 4px;
    selection-background-color: @hover@; selection-color: @text@; color: @text@; outline: 0; }
QSpinBox, QDoubleSpinBox { padding-right: 22px; }
QSpinBox::up-button, QDoubleSpinBox::up-button { subcontrol-origin: border; subcontrol-position: top right;
    width: 20px; border: none; border-left: 1px solid @border@; border-top-right-radius: 6px; }
QSpinBox::down-button, QDoubleSpinBox::down-button { subcontrol-origin: border; subcontrol-position: bottom right;
    width: 20px; border: none; border-left: 1px solid @border@; border-bottom-right-radius: 6px; }
QSpinBox::up-button:hover, QDoubleSpinBox::up-button:hover, QSpinBox::down-button:hover, QDoubleSpinBox::down-button:hover { background: @raised@; }
QSpinBox::up-arrow, QDoubleSpinBox::up-arrow { image: url(@IMG@/up.png); width: 9px; height: 9px; }
QSpinBox::down-arrow, QDoubleSpinBox::down-arrow { image: url(@IMG@/down.png); width: 9px; height: 9px; }
QSpinBox::up-arrow:disabled, QDoubleSpinBox::up-arrow:disabled { image: url(@IMG@/up-disabled.png); }
QSpinBox::down-arrow:disabled, QDoubleSpinBox::down-arrow:disabled { image: url(@IMG@/down-disabled.png); }
QLabel { color: @text@; }
QLabel#muted { color: @muted@; }
QLabel#section { color: @muted@; font-size: 7.5pt; font-weight: 700; letter-spacing: 1px; }
QLabel#value { color: @text@; font-weight: 600; }
QLabel#lcd { color: @accent@; font-family: "Consolas"; font-size: 12pt; padding: 0 4px; }
QLabel#busy { color: @accent@; padding-right: 12px; }
QGroupBox { border: 1px solid @border@; border-radius: 8px; margin-top: 14px; padding: 8px 6px 6px 6px; color: @muted@; }
QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px; color: @muted@; font-weight: 600; }
QCheckBox { color: @text@; spacing: 8px; }
QCheckBox::indicator { width: 15px; height: 15px; border: 1px solid @strong@; border-radius: 4px; background: @window@; }
QCheckBox::indicator:hover { border-color: @accent@; }
QCheckBox::indicator:checked { background: @accent@; border-color: @accent@; image: url(@IMG@/check.png); }
QCheckBox::indicator:disabled { border-color: @border@; background: @surface@; }
QCheckBox:disabled { color: @faint@; }
QRadioButton { color: @text@; spacing: 8px; }
QSlider::groove:horizontal { height: 4px; background: @groove@; border-radius: 2px; }
QSlider::sub-page:horizontal { background: @accent@; border-radius: 2px; }
QSlider::handle:horizontal { background: @handle@; width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; }
QSlider::handle:horizontal:hover { background: @handleHover@; }
/* In a menu (the record button's): the groove on the menu's raised background needs more contrast */
QMenu QSlider::groove:horizontal { background: @window@; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 0; }
QScrollBar::handle:horizontal { background: @scroll@; min-width: 30px; border-radius: 3px; margin: 2px; }
QScrollBar::handle:horizontal:hover { background: @strong@; }
QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }
QScrollBar::handle:vertical { background: @scroll@; min-height: 30px; border-radius: 3px; margin: 2px; }
QScrollBar::handle:vertical:hover { background: @strong@; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: none; }
QListWidget, QTreeWidget, QTableWidget { background: @window@; color: @text@; border: 1px solid @border@; border-radius: 6px; outline: 0; }
QListWidget::item { padding: 5px 6px; border-radius: 4px; }
QListWidget::item:selected, QTreeWidget::item:selected { background: @hover@; color: @accent@; }
QListWidget::item:hover { background: @raised@; }
QHeaderView::section { background: @panel@; color: @muted@; border: none; border-bottom: 1px solid @border@; padding: 4px; }
QStatusBar { background: @window@; color: @muted@; border-top: 1px solid @border@; }
QStatusBar::item { border: none; }
QProgressBar { background: @raised@; border: none; border-radius: 3px; height: 6px; text-align: center; color: transparent; }
QProgressBar::chunk { background: @accent@; border-radius: 3px; }
QToolTip { background: @raised@; color: @text@; border: 1px solid @strong@; padding: 5px 7px; }
QTabWidget::pane { border: none; }
QTabBar::tab { background: transparent; color: @muted@; padding: 6px 12px; border-bottom: 2px solid transparent; }
QTabBar::tab:selected { color: @text@; border-bottom-color: @accent@; }
QSplitter::handle { background: @border@; }
QFrame#transport { background: @panel@; border-bottom: 1px solid @border@; }
QFrame#hline { background: @border@; max-height: 1px; border: none; }
QScrollArea#pageScroll { background: @pageBackdrop@; }
/* A dark page lies on the darkest shade, as PageView paints around it (no lighter frame). */
QScrollArea#pageScroll[paper="false"] { background: @window@; }
QFrame#suggestBar { background: @accent36@; border-bottom: 1px solid @accent115@; }
QFrame#suggestBar QLabel { background: transparent; }
QToolBar#editorBar { background: @panel@; border: none; border-top: 1px solid @border@; border-bottom: 1px solid @border@;
    padding: 2px 6px; spacing: 1px; }
QToolBar#editorBar QToolButton { padding: 3px 4px; }
/* The selected note on one line under the editor (Inspector) */
QWidget#noteBar { background: @panel@; border-top: 1px solid @border@; }
QWidget#noteBar QLabel { background: transparent; }
QFrame#noteBarDivider { background: @border@; border: none; }
QWidget#noteBar QToolButton { padding: 2px 6px; border-radius: 4px; }
QToolButton#positionsButton:checked { background: @accent36@; border: 1px solid @accent115@; color: @accent@; }
/* The effect pedals (SoundPanel): the shown one raised, the ones that are on in the accent */
QToolButton#fxChip { padding: 3px 6px; border: 1px solid @border@; border-radius: 5px; color: @muted@; background: transparent; }
QToolButton#fxChip:hover { color: @text@; border-color: @borderHover@; }
QToolButton#fxChip:checked { background: @raised@; color: @text@; border-color: @strong@; }
QToolButton#fxChip[fxOn="true"] { color: @accent@; font-weight: 700; }
QToolButton#fxChip[fxOn="true"]:checked { border-color: @accent115@; }
QToolButton#layoutButton::menu-indicator, QToolButton#exportButton::menu-indicator { image: none; width: 0px; }
/* A row of joined choices (bars per row in the Layout panel): the chosen one in the accent */
QToolButton#segment { color: @muted@; background: @window@; border: 1px solid @strong@; border-radius: 0px; padding: 4px 10px; }
QToolButton#segment[edge="mid"], QToolButton#segment[edge="last"] { border-left: none; }
QToolButton#segment[edge="first"] { border-top-left-radius: 6px; border-bottom-left-radius: 6px; }
QToolButton#segment[edge="last"] { border-top-right-radius: 6px; border-bottom-right-radius: 6px; }
QToolButton#segment:hover { color: @text@; background: @hover@; }
QToolButton#segment:checked { color: @accent@; background: @accent36@; font-weight: 600; }
QSplitter#editorSplit::handle { background: @strong@; border-top: 2px solid @window@; border-bottom: 2px solid @window@; }
QSplitter#editorSplit::handle:hover { background: @accent@; }
QFrame#vline { background: @border@; border: none; }
/* A/B: the source heard right now lights up (no text appears, so nothing moves) */
QFrame#transport QToolButton[hearing="original"] { background: @info36@; border-color: @info@; color: @info@; }
QFrame#transport QToolButton[hearing="tab"] { background: @accent36@; border-color: @accent@; color: @accent@; }
/* Recording: the record button glows red (count-in: only its border) */
QFrame#transport QToolButton#recordButton[recording="recording"] { background: @record36@; border: 1px solid @record@; }
QFrame#transport QToolButton#recordButton[recording="countin"] { border: 1px solid @record@; }
/* Its arrow (the record menu) is part of the button, not a box of its own */
QFrame#transport QToolButton#recordButton { padding-right: 15px; }
QFrame#transport QToolButton#recordButton::menu-button { width: 13px; border: none; border-left: 1px solid transparent; background: transparent;
    border-top-right-radius: 6px; border-bottom-right-radius: 6px; }
QFrame#transport QToolButton#recordButton::menu-button:hover { background: @hover@; border-left-color: @border@; }
QFrame#transport QToolButton#recordButton::menu-arrow { image: url(@IMG@/down.png); width: 8px; height: 8px; }
QFrame#transport QToolButton#recordButton::menu-arrow:open { image: url(@IMG@/down-hover.png); }
QLabel#subsection { color: @faint@; font-size: 7pt; font-weight: 700; letter-spacing: 1px; padding-top: 4px; }
QLabel#pluginTitle { color: @text@; font-size: 8.5pt; font-weight: 800; letter-spacing: 2px; background: transparent; }
QLabel#pluginSub { color: @muted@; font-size: 7pt; background: transparent; }
QComboBox#lcdCombo { background: @lcd@; color: @accent@; font-family: "Consolas"; font-size: 8.5pt;
    border: 1px solid @strong@; border-radius: 4px; padding: 2px 20px 2px 6px; min-height: 16px; }
QComboBox#lcdCombo::drop-down { width: 16px; }
QToolButton#stepper { color: @muted@; font-size: 12pt; font-weight: 700; padding: 0px 3px; border-radius: 4px; }
QToolButton#stepper:hover { color: @accent@; background: @raised@; }
QToolButton#stepper::menu-indicator { image: none; width: 0px; }
/* Save and delete next to a preset box; save is lit while the sound is not one of your presets */
QToolButton#presetButton { padding: 1px; border: 1px solid transparent; border-radius: 4px; background: transparent; }
QToolButton#presetButton:hover { background: @raised@; border-color: @border@; }
QToolButton#presetButton[unsaved="true"] { background: @accent36@; border-color: @accent115@; }
QToolButton#presetButton[unsaved="true"]:hover { border-color: @accent@; }
QPushButton#channelName { background: transparent; border: 1px solid transparent; border-radius: 4px; color: @text@;
    font-weight: 600; padding: 2px 6px; text-align: left; }
QPushButton#channelName:hover { background: @raised@; }
QPushButton#channelName:checked { background: @accent36@; border-color: @accent115@; color: @accent@; }
/* Mute and solo: small hardware buttons, raised; lit (record red, accent) when on */
QToolButton#muteButton, QToolButton#soloButton { font-weight: 800; font-size: 7.5pt; padding: 0px; color: @muted@;
    border: 1px solid @strong@; border-bottom-color: @window@; border-radius: 4px;
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 @hover@, stop:1 @raised@); }
QToolButton#muteButton:hover, QToolButton#soloButton:hover { color: @text@; border-color: @borderHover@; }
QToolButton#muteButton:pressed, QToolButton#soloButton:pressed { background: @raised@; padding-top: 1px; }
QToolButton#muteButton:checked { color: #ffffff; border-color: @record@;
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 @recordLight@, stop:1 @record@); }
QToolButton#soloButton:checked { color: #ffffff; border-color: @accent@;
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 @accentLight@, stop:1 @accent@); }

QLabel#dbReadout { color: @muted@; font-family: "Consolas"; font-size: 8pt; }
QLabel#mixHint { color: @faint@; font-size: 7pt; }
)";
    const QColor groove = c.dark ? c.raised : c.border;
    const QColor scroll = c.dark ? c.raisedHover : c.borderStrong;
    const std::vector<std::pair<QString, QString>> tokens = {
        {"@window@", c.window.name()},
        {"@panel@", c.panel.name()},
        {"@surface@", c.surface.name()},
        {"@raised@", c.raised.name()},
        {"@hover@", c.raisedHover.name()},
        {"@border@", c.border.name()},
        {"@strong@", c.borderStrong.name()},
        {"@borderHover@", c.borderHover.name()},
        {"@text@", c.text.name()},
        {"@muted@", c.textMuted.name()},
        {"@faint@", c.textFaint.name()},
        {"@accent36@", rgba(c.accent, 36)},
        {"@accent115@", rgba(c.accent, 115)},
        {"@accentHover@", c.accentHover.name()},
        {"@accentPressed@", c.accentPressed.name()},
        {"@accent@", c.accent.name()},
        {"@onAccent@", c.onAccent.name()},
        {"@recordHover@", c.record.lighter(115).name()},
        {"@record@", c.record.name()},
        {"@handleHover@", c.handleHover.name()},
        {"@handle@", c.dark ? c.text.name() : c.textMuted.name()},
        {"@groove@", groove.name()},
        {"@scroll@", scroll.name()},
        {"@pageBackdrop@", c.backdrop.name()},
        {"@info36@", rgba(c.info, 36)},
        {"@info@", c.info.name()},
        {"@accentLight@", c.accent.lighter(118).name()},
        {"@recordLight@", c.record.lighter(122).name()},
        {"@record36@", rgba(c.record, 46)},
        {"@lcd@", (c.dark ? c.window.darker(125) : c.surface).name()},
    };
    for (const auto& [k, v] : tokens) qss.replace(k, v);
    qss.replace("@IMG@", uiImageDir());
    app.setStyleSheet(qss);
}

}  // namespace

// The window's own title bar (Windows 11) in the theme's colours: the caption as the menu bar under
// it, the text and the border to match. Older Windows ignores the colours.
void styleTitleBar(QWidget* w) {
#ifdef Q_OS_WIN
    if (!w || !w->isWindow() || !w->testAttribute(Qt::WA_WState_Created)) return;
    const Palette& c = colors();
    const auto hwnd = reinterpret_cast<HWND>(w->winId());
    auto ref = [](const QColor& q) { return static_cast<COLORREF>(RGB(q.red(), q.green(), q.blue())); };
    const BOOL dark = c.dark ? TRUE : FALSE;
    const COLORREF caption = ref(c.window), text = ref(c.text), border = ref(c.border);
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof dark);         // DWMWA_USE_IMMERSIVE_DARK_MODE
    DwmSetWindowAttribute(hwnd, 35, &caption, sizeof caption);   // DWMWA_CAPTION_COLOR
    DwmSetWindowAttribute(hwnd, 36, &text, sizeof text);         // DWMWA_TEXT_COLOR
    DwmSetWindowAttribute(hwnd, 34, &border, sizeof border);     // DWMWA_BORDER_COLOR
#else
    (void)w;
#endif
}

namespace {
// Gives every new window (the main window, dialogs) the themed title bar when it is shown.
class TitleBarStyler : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject* o, QEvent* e) override {
        if (e->type() == QEvent::Show)
            if (auto* w = qobject_cast<QWidget*>(o); w && w->isWindow() &&
                                                   (w->windowType() == Qt::Window || w->windowType() == Qt::Dialog))
                styleTitleBar(w);
        return false;
    }
};
}  // namespace

void installWheelGuard(QApplication& app) {
    static WheelGuard* guard = nullptr;
    if (!guard) {
        guard = new WheelGuard(&app);
        app.installEventFilter(guard);
    }
}

void endAltWheel(QWidget* w, const QWheelEvent* e) {
    QMouseEvent move(QEvent::MouseMove, e->position(), e->globalPosition(), Qt::NoButton, e->buttons(), e->modifiers());
    QApplication::sendEvent(w, &move);
}

void applyTheme(QApplication& app) {
    installWheelGuard(app);
    app.installEventFilter(new TitleBarStyler(&app));
    current() = themeWithAccent(QSettings().value("ui/theme", kDefaultTheme).toString());
    applyCurrentTheme(app);
    applyMotionEffects();
}

void applyMotionEffects() {
    // Menus and combo lists fold out, tooltips fade (Qt's own popup effects).
    const bool on = motion::enabled();
    for (Qt::UIEffect e : {Qt::UI_AnimateMenu, Qt::UI_FadeMenu, Qt::UI_AnimateCombo, Qt::UI_AnimateTooltip,
                           Qt::UI_FadeTooltip})
        QApplication::setEffectEnabled(e, on);
}

namespace {
// Makes `p` the current palette: the new colours fade in over the old ones, then the style
// sheet, icons, title bars and every widget follow.
void switchTo(QApplication& app, const Palette& p) {
    for (QWidget* w : QApplication::topLevelWidgets())
        if (w->isVisible() && !w->isMinimized() && (w->windowType() == Qt::Window || w->windowType() == Qt::Dialog))
            motion::crossfade(w, 320);
    current() = p;
    applyCurrentTheme(app);
    refreshIcons();
    emit ThemeNotifier::instance().changed();
    for (QWidget* w : QApplication::topLevelWidgets()) styleTitleBar(w);
    for (QWidget* w : QApplication::allWidgets()) w->update();
}
}  // namespace

void setTheme(QApplication& app, const QString& name) {
    const Palette p = themeWithAccent(name);
    QSettings().setValue("ui/theme", p.name);
    switchTo(app, p);
}

void setAccent(QApplication& app, const QColor& accent) {
    const Palette& base = themePalette(colors().name);
    QSettings s;
    if (!accent.isValid() || accent.rgb() == base.accent.rgb()) s.remove(accentKey(base.name));
    else s.setValue(accentKey(base.name), accent.name());
    switchTo(app, withAccent(base, accent));
}

QColor confidenceColor(double c) {
    const Palette& p = colors();
    auto mix = [](const QColor& a, const QColor& b, double t) {
        t = std::clamp(t, 0.0, 1.0);
        return QColor::fromRgbF(static_cast<float>(a.redF() + (b.redF() - a.redF()) * t),
                                static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * t),
                                static_cast<float>(a.blueF() + (b.blueF() - a.blueF()) * t));
    };
    if (c < 0.5) return mix(p.lowConfidence, p.midConfidence, (c - 0.3) / 0.2);
    return mix(p.midConfidence, p.success, (c - 0.6) / 0.25);
}

}  // namespace fl::ui

namespace fl::ui {

QColor laneColor(int lane) {
    const Palette& p = colors();
    if (lane <= 0) return p.waveform;
    // Hues away from the accent (amber), the confidence colours and the loop blue.
    static constexpr int kHues[] = {285, 160, 330, 45, 250, 110};
    const int hue = kHues[(lane - 1) % 6];
    return QColor::fromHsl(hue, p.dark ? 150 : 170, p.dark ? 150 : 110);
}

QColor laneTint(const QColor& base, int lane, double amount) {
    if (lane < 1) return base;
    const QColor c = laneColor(lane);
    const float t = static_cast<float>(std::clamp(amount, 0.0, 1.0));
    QColor out = QColor::fromRgbF(base.redF() + (c.redF() - base.redF()) * t, base.greenF() + (c.greenF() - base.greenF()) * t,
                                  base.blueF() + (c.blueF() - base.blueF()) * t);
    out.setAlpha(base.alpha());
    return out;
}

}  // namespace fl::ui
