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

Palette makeStudio() { return Palette{}; }

Palette makeGraphite() {
    Palette p;
    p.name = "Graphite";
    p.window = QColor(0x12, 0x12, 0x13);
    p.panel = QColor(0x18, 0x18, 0x1a);
    p.surface = QColor(0x1e, 0x1e, 0x20);
    p.raised = QColor(0x28, 0x28, 0x2b);
    p.raisedHover = QColor(0x33, 0x33, 0x37);
    p.border = QColor(0x2b, 0x2b, 0x2f);
    p.borderStrong = QColor(0x3c, 0x3c, 0x42);
    p.borderHover = QColor(0x4a, 0x4a, 0x52);
    p.text = QColor(0xe6, 0xe6, 0xe8);
    p.textMuted = QColor(0x9a, 0x9a, 0xa2);
    p.textFaint = QColor(0x63, 0x63, 0x6b);
    p.accent = QColor(0x4c, 0x8d, 0xff);
    p.accentSoft = QColor(0x4c, 0x8d, 0xff, 0x40);
    p.accentHover = QColor(0x6a, 0xa1, 0xff);
    p.accentPressed = QColor(0x3a, 0x76, 0xe0);
    p.onAccent = QColor(0xff, 0xff, 0xff);
    p.info = QColor(0xa7, 0x8b, 0xfa);
    p.edited = QColor(0xc4, 0xb0, 0xff);
    p.playingBg = QColor(0x1b, 0x31, 0x5c);
    p.waveform = QColor(0x8f, 0x9c, 0xb3);
    p.waveformDim = QColor(0x4e, 0x56, 0x66);
    p.staffLine = QColor(0x48, 0x48, 0x4e);
    p.barLine = QColor(0x6c, 0x6c, 0x74);
    p.beatLine = QColor(0x29, 0x29, 0x2d);
    p.lowConfidence = QColor(0xe8, 0x6a, 0x5c);
    p.midConfidence = QColor(0xe0, 0xb5, 0x4f);
    p.success = QColor(0x5f, 0xbf, 0x80);
    p.record = QColor(0xef, 0x44, 0x44);
    p.backdrop = QColor(0x34, 0x34, 0x38);
    return p;
}

Palette makeMidnight() {
    Palette p;
    p.name = "Midnight";
    p.window = QColor(0x0c, 0x12, 0x1f);
    p.panel = QColor(0x10, 0x18, 0x2a);
    p.surface = QColor(0x14, 0x1e, 0x33);
    p.raised = QColor(0x1c, 0x28, 0x42);
    p.raisedHover = QColor(0x25, 0x33, 0x51);
    p.border = QColor(0x21, 0x2e, 0x48);
    p.borderStrong = QColor(0x31, 0x42, 0x66);
    p.borderHover = QColor(0x3d, 0x52, 0x7c);
    p.text = QColor(0xdb, 0xe4, 0xf3);
    p.textMuted = QColor(0x8a, 0x9a, 0xb8);
    p.textFaint = QColor(0x55, 0x64, 0x88);
    p.accent = QColor(0x2d, 0xd4, 0xbf);
    p.accentSoft = QColor(0x2d, 0xd4, 0xbf, 0x40);
    p.accentHover = QColor(0x5e, 0xe2, 0xd1);
    p.accentPressed = QColor(0x22, 0xb3, 0xa1);
    p.onAccent = QColor(0x0c, 0x12, 0x1f);
    p.info = QColor(0x81, 0x8c, 0xf8);
    p.edited = QColor(0xa5, 0xae, 0xff);
    p.playingBg = QColor(0x0f, 0x4a, 0x48);
    p.waveform = QColor(0x5b, 0x8d, 0xef);
    p.waveformDim = QColor(0x34, 0x4f, 0x82);
    p.staffLine = QColor(0x39, 0x49, 0x69);
    p.barLine = QColor(0x5c, 0x6e, 0x92);
    p.beatLine = QColor(0x1b, 0x26, 0x3e);
    p.lowConfidence = QColor(0xf0, 0x71, 0x6b);
    p.midConfidence = QColor(0xe9, 0xc4, 0x6a);
    p.success = QColor(0x4a, 0xd0, 0x8e);
    p.record = QColor(0xff, 0x4d, 0x5e);
    p.backdrop = QColor(0x26, 0x31, 0x47);
    return p;
}

Palette makeRosewood() {
    Palette p;
    p.name = "Rosewood";
    p.window = QColor(0x19, 0x14, 0x12);
    p.panel = QColor(0x20, 0x19, 0x16);
    p.surface = QColor(0x26, 0x1f, 0x1b);
    p.raised = QColor(0x31, 0x27, 0x22);
    p.raisedHover = QColor(0x3c, 0x30, 0x2a);
    p.border = QColor(0x35, 0x2a, 0x24);
    p.borderStrong = QColor(0x49, 0x3a, 0x32);
    p.borderHover = QColor(0x5a, 0x48, 0x3e);
    p.text = QColor(0xec, 0xe1, 0xd7);
    p.textMuted = QColor(0xa8, 0x96, 0x8a);
    p.textFaint = QColor(0x6e, 0x5f, 0x55);
    p.accent = QColor(0xe0, 0x7a, 0x5f);
    p.accentSoft = QColor(0xe0, 0x7a, 0x5f, 0x40);
    p.accentHover = QColor(0xea, 0x93, 0x7c);
    p.accentPressed = QColor(0xc7, 0x65, 0x4b);
    p.onAccent = QColor(0x19, 0x14, 0x12);
    p.info = QColor(0x81, 0xb2, 0x9a);
    p.edited = QColor(0xa3, 0xd1, 0xba);
    p.playingBg = QColor(0x58, 0x2e, 0x22);
    p.waveform = QColor(0xc9, 0xa2, 0x7e);
    p.waveformDim = QColor(0x75, 0x5d, 0x4b);
    p.staffLine = QColor(0x57, 0x47, 0x3f);
    p.barLine = QColor(0x7e, 0x6a, 0x5e);
    p.beatLine = QColor(0x2e, 0x25, 0x20);
    p.lowConfidence = QColor(0xe2, 0x6d, 0x5a);
    p.midConfidence = QColor(0xe0, 0xb8, 0x6a);
    p.success = QColor(0x8f, 0xc0, 0x7e);
    p.record = QColor(0xe8, 0x4a, 0x4a);
    p.backdrop = QColor(0x3a, 0x30, 0x2b);
    return p;
}

Palette makeDaylight() {
    Palette p;
    p.name = "Daylight";
    p.dark = false;
    p.window = QColor(0xf2, 0xf3, 0xf5);
    p.panel = QColor(0xea, 0xec, 0xef);
    p.surface = QColor(0xff, 0xff, 0xff);
    p.raised = QColor(0xff, 0xff, 0xff);
    p.raisedHover = QColor(0xe9, 0xec, 0xf0);
    p.border = QColor(0xd8, 0xdc, 0xe2);
    p.borderStrong = QColor(0xc2, 0xc8, 0xd1);
    p.borderHover = QColor(0x9e, 0xa6, 0xb2);
    p.text = QColor(0x1f, 0x23, 0x28);
    p.textMuted = QColor(0x5c, 0x65, 0x70);
    p.textFaint = QColor(0x9a, 0xa3, 0xad);
    p.accent = QColor(0x25, 0x63, 0xeb);
    p.accentSoft = QColor(0x25, 0x63, 0xeb, 0x30);
    p.accentHover = QColor(0x3b, 0x76, 0xf6);
    p.accentPressed = QColor(0x1d, 0x4e, 0xc0);
    p.onAccent = QColor(0xff, 0xff, 0xff);
    p.info = QColor(0x08, 0x91, 0xb2);
    p.edited = QColor(0x0b, 0x72, 0x8c);
    p.playingBg = QColor(0xd6, 0xe4, 0xff);
    p.waveform = QColor(0x3b, 0x6f, 0xb6);
    p.waveformDim = QColor(0xa9, 0xbc, 0xd8);
    p.staffLine = QColor(0xb4, 0xbb, 0xc5);
    p.barLine = QColor(0x8a, 0x93, 0x9e);
    p.beatLine = QColor(0xe6, 0xe9, 0xed);
    p.lowConfidence = QColor(0xd0, 0x4a, 0x32);
    p.midConfidence = QColor(0xb7, 0x80, 0x10);
    p.success = QColor(0x2a, 0x93, 0x50);
    p.record = QColor(0xdc, 0x26, 0x26);
    p.handleHover = QColor(0x25, 0x63, 0xeb);
    p.backdrop = QColor(0xc9, 0xce, 0xd6);
    return p;
}

Palette makeSand() {
    Palette p;
    p.name = "Sand";
    p.dark = false;
    p.window = QColor(0xf3, 0xef, 0xe7);
    p.panel = QColor(0xeb, 0xe5, 0xda);
    p.surface = QColor(0xfb, 0xf9, 0xf4);
    p.raised = QColor(0xff, 0xfd, 0xf8);
    p.raisedHover = QColor(0xef, 0xe9, 0xde);
    p.border = QColor(0xdc, 0xd3, 0xc3);
    p.borderStrong = QColor(0xc8, 0xbd, 0xaa);
    p.borderHover = QColor(0xa8, 0x9b, 0x86);
    p.text = QColor(0x2b, 0x26, 0x20);
    p.textMuted = QColor(0x6e, 0x64, 0x57);
    p.textFaint = QColor(0xa3, 0x98, 0x86);
    p.accent = QColor(0xb4, 0x54, 0x2d);
    p.accentSoft = QColor(0xb4, 0x54, 0x2d, 0x30);
    p.accentHover = QColor(0xc6, 0x66, 0x3e);
    p.accentPressed = QColor(0x96, 0x44, 0x23);
    p.onAccent = QColor(0xff, 0xff, 0xff);
    p.info = QColor(0x3f, 0x7f, 0x74);
    p.edited = QColor(0x2f, 0x6b, 0x61);
    p.playingBg = QColor(0xf3, 0xd9, 0xc8);
    p.waveform = QColor(0x8a, 0x6f, 0x4e);
    p.waveformDim = QColor(0xcd, 0xbd, 0xa5);
    p.staffLine = QColor(0xc2, 0xb6, 0xa2);
    p.barLine = QColor(0x9a, 0x8d, 0x78);
    p.beatLine = QColor(0xea, 0xe3, 0xd7);
    p.lowConfidence = QColor(0xc2, 0x41, 0x2b);
    p.midConfidence = QColor(0xa8, 0x76, 0x12);
    p.success = QColor(0x3e, 0x8a, 0x4c);
    p.record = QColor(0xd1, 0x2f, 0x2f);
    p.handleHover = QColor(0xb4, 0x54, 0x2d);
    p.backdrop = QColor(0xcf, 0xc6, 0xb5);
    return p;
}

// New users (no saved choice) get Rosewood.
const QString kDefaultTheme = QStringLiteral("Rosewood");

const std::vector<Palette>& allThemes() {
    static const std::vector<Palette> themes = {makeStudio(),   makeGraphite(), makeMidnight(),
                                                makeRosewood(), makeDaylight(), makeSand()};
    return themes;
}

Palette& current() {
    static Palette p = themePalette(kDefaultTheme);
    return p;
}

}  // namespace

const Palette& colors() { return current(); }

QStringList themeNames() {
    QStringList names;
    for (const Palette& p : allThemes()) names << p.name;
    return names;
}

const Palette& themePalette(const QString& name) {
    for (const Palette& p : allThemes())
        if (p.name.compare(name, Qt::CaseInsensitive) == 0) return p;
    return allThemes().front();
}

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
    QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/ui-v3-" + c.name.toLower();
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
    current() = themePalette(QSettings().value("ui/theme", kDefaultTheme).toString());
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

void setTheme(QApplication& app, const QString& name) {
    // The new colours fade in over the old ones.
    for (QWidget* w : QApplication::topLevelWidgets())
        if (w->isVisible() && !w->isMinimized() && (w->windowType() == Qt::Window || w->windowType() == Qt::Dialog))
            motion::crossfade(w, 320);
    current() = themePalette(name);
    QSettings().setValue("ui/theme", current().name);
    applyCurrentTheme(app);
    refreshIcons();
    emit ThemeNotifier::instance().changed();
    for (QWidget* w : QApplication::topLevelWidgets()) styleTitleBar(w);
    for (QWidget* w : QApplication::allWidgets()) w->update();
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
