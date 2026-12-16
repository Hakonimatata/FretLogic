#include "gui/palette.h"

#include <algorithm>
#include <cmath>

namespace fl::ui {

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

// Coral on charcoal: the colours of the app icon. Neutral greys, a warm off-white text and the
// coral F as the accent, with a cool blue for the loop range so the two never meet.
Palette makeCharcoal() {
    Palette p;
    p.name = "Charcoal";
    p.window = QColor(0x17, 0x17, 0x1a);
    p.panel = QColor(0x1c, 0x1c, 0x1f);
    p.surface = QColor(0x21, 0x21, 0x24);
    p.raised = QColor(0x2d, 0x2d, 0x31);
    p.raisedHover = QColor(0x38, 0x38, 0x3d);
    p.border = QColor(0x2c, 0x2c, 0x30);
    p.borderStrong = QColor(0x3e, 0x3e, 0x44);
    p.borderHover = QColor(0x4d, 0x4d, 0x54);
    p.text = QColor(0xec, 0xea, 0xe8);
    p.textMuted = QColor(0x9e, 0x9b, 0x9c);
    p.textFaint = QColor(0x67, 0x65, 0x6b);
    p.accent = QColor(0xff, 0x6b, 0x57);
    p.accentSoft = QColor(0xff, 0x6b, 0x57, 0x40);
    p.accentHover = QColor(0xff, 0x86, 0x75);
    p.accentPressed = QColor(0xe2, 0x55, 0x42);
    p.onAccent = QColor(0x17, 0x17, 0x1a);
    p.info = QColor(0x6c, 0xb4, 0xd6);
    p.edited = QColor(0x9e, 0xd0, 0xe8);
    p.playingBg = QColor(0x52, 0x2a, 0x25);
    p.waveform = QColor(0x9e, 0x9e, 0xa6);
    p.waveformDim = QColor(0x58, 0x58, 0x5f);
    p.staffLine = QColor(0x48, 0x48, 0x4e);
    p.barLine = QColor(0x6e, 0x6e, 0x76);
    p.beatLine = QColor(0x28, 0x28, 0x2c);
    p.lowConfidence = QColor(0xf2, 0x5f, 0x7e);
    p.midConfidence = QColor(0xe6, 0xb6, 0x5c);
    p.success = QColor(0x5f, 0xc0, 0x8a);
    p.record = QColor(0xf0, 0x40, 0x48);
    p.backdrop = QColor(0x35, 0x35, 0x39);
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

QColor mix(const QColor& a, const QColor& b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    auto ch = [t](int x, int y) { return static_cast<int>(std::lround(x + (y - x) * t)); };
    return QColor(ch(a.red(), b.red()), ch(a.green(), b.green()), ch(a.blue(), b.blue()));
}

double luminance(const QColor& c) {
    auto lin = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}

bool sameRgb(const QColor& a, const QColor& b) { return a.rgb() == b.rgb(); }

}  // namespace

const std::vector<Palette>& builtinThemes() {
    static const std::vector<Palette> themes = {makeStudio(),   makeGraphite(), makeMidnight(),
                                                makeRosewood(), makeCharcoal(), makeDaylight(),
                                                makeSand()};
    return themes;
}

const Palette* findTheme(const QString& name) {
    for (const Palette& p : builtinThemes())
        if (p.name.compare(name, Qt::CaseInsensitive) == 0) return &p;
    return nullptr;
}

std::vector<AccentChoice> accentChoices(const Palette& theme) {
    // {name, on a dark theme, on a light theme}. The built-in themes' own accents are among them.
    struct Hue {
        const char* name;
        QRgb dark, light;
    };
    static constexpr Hue kHues[] = {
        {"Amber", 0xe8a33d, 0xb45309},  {"Coral", 0xe07a5f, 0xb4542d},  {"Rose", 0xf7768e, 0xd6304f},
        {"Fuchsia", 0xe879f9, 0xc026d3}, {"Violet", 0xa78bfa, 0x7c3aed}, {"Blue", 0x4c8dff, 0x2563eb},
        {"Sky", 0x38bdf8, 0x0369a1},     {"Teal", 0x2dd4bf, 0x0f766e},   {"Green", 0x4ade80, 0x15803d},
        {"Yellow", 0xfacc15, 0xa16207},
    };
    std::vector<AccentChoice> out;
    bool hasDefault = false;
    for (const Hue& h : kHues) {
        AccentChoice c{QString::fromLatin1(h.name), QColor::fromRgb(theme.dark ? h.dark : h.light)};
        c.themeDefault = sameRgb(c.color, theme.accent);
        hasDefault = hasDefault || c.themeDefault;
        out.push_back(c);
    }
    if (!hasDefault) out.insert(out.begin(), AccentChoice{theme.name, QColor::fromRgb(theme.accent.rgb()), true});
    return out;
}

Palette withAccent(const Palette& theme, const QColor& accent) {
    if (!accent.isValid() || sameRgb(accent, theme.accent)) return theme;
    Palette p = theme;
    const QColor a = QColor::fromRgb(accent.rgb());
    p.accent = a;
    p.accentSoft = QColor(a.red(), a.green(), a.blue(), theme.accentSoft.alpha());
    p.accentHover = mix(a, Qt::white, theme.dark ? 0.15 : 0.12);
    p.accentPressed = mix(a, Qt::black, 0.15);
    // Text on the accent: white or the theme's darkest ink, whichever stands out more.
    const QColor ink = theme.dark ? theme.window : theme.text;
    p.onAccent = contrastRatio(Qt::white, a) >= contrastRatio(ink, a) ? QColor(Qt::white) : ink;
    p.playingBg = theme.dark ? mix(theme.window, a, 0.30) : mix(theme.surface, a, 0.18);
    if (!theme.dark) p.handleHover = a;
    return p;
}

double contrastRatio(const QColor& a, const QColor& b) {
    const double la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

}  // namespace fl::ui
