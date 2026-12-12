#pragma once
// The colour themes as plain data: the built-in palettes and the accent colour you can pick
// for each. Only Qt Gui (QColor), so the tests can check every combination.

#include <QColor>
#include <QString>
#include <vector>

namespace fl::ui {

struct Palette {
    QString name = "Studio";
    bool dark = true;
    QColor window{0x15, 0x17, 0x1b};      // deepest background
    QColor panel{0x1b, 0x1e, 0x23};       // docks / side panels
    QColor surface{0x20, 0x24, 0x2a};     // editors / canvases
    QColor raised{0x29, 0x2e, 0x35};      // buttons, inputs
    QColor raisedHover{0x33, 0x39, 0x42};
    QColor border{0x2f, 0x34, 0x3c};
    QColor borderStrong{0x40, 0x47, 0x51};
    QColor borderHover{0x4d, 0x55, 0x60};
    QColor text{0xd9, 0xdd, 0xe3};
    QColor textMuted{0x8b, 0x94, 0xa1};
    QColor textFaint{0x5d, 0x65, 0x70};
    QColor accent{0xe8, 0xa3, 0x3d};      // playhead, selection, the fingering path
    QColor accentSoft{0xe8, 0xa3, 0x3d, 0x40};
    QColor accentHover{0xf0, 0xb2, 0x57};
    QColor accentPressed{0xd3, 0x92, 0x32};
    QColor onAccent{0x15, 0x17, 0x1b};    // text on an accent background
    QColor info{0x5b, 0xa8, 0xc9};        // loop range, locked notes
    QColor edited{0x7c, 0xc0, 0xdd};      // notes you entered or edited
    QColor playingBg{0x5a, 0x3f, 0x18};   // note under the playhead
    QColor waveform{0x6c, 0x8c, 0xb8};
    QColor waveformDim{0x54, 0x6c, 0x8f};
    QColor staffLine{0x4a, 0x51, 0x5c};
    QColor barLine{0x6a, 0x72, 0x7e};
    QColor beatLine{0x2c, 0x31, 0x38};
    QColor lowConfidence{0xd9, 0x6a, 0x4a};
    QColor midConfidence{0xd8, 0xb0, 0x5a};
    QColor success{0x6c, 0xb8, 0x7a};
    QColor record{0xe5, 0x48, 0x4d};      // the record button and recording clips
    QColor handleHover{0xff, 0xff, 0xff}; // slider handle under the mouse
    QColor backdrop{0x3a, 0x3e, 0x45};    // behind white paper pages
};

// The built-in themes in menu order, each with its own accent.
const std::vector<Palette>& builtinThemes();
// The theme of that name (case ignored), or nullptr.
const Palette* findTheme(const QString& name);

struct AccentChoice {
    QString name;          // "Amber", "Blue", ...
    QColor color;
    bool themeDefault = false;  // the theme's own accent
};
// The accents offered for a theme: ten hues, each in a shade that reads on the theme's
// background (bright on dark themes, deep on light ones). The theme's own accent is among them.
std::vector<AccentChoice> accentChoices(const Palette& theme);

// `theme` with `accent` as its accent colour. The shades that go with it follow: hover,
// pressed and soft (selection fill), the text on it, the background of the playing note and,
// in light themes, the slider handle under the mouse. The theme's own accent or an invalid
// colour returns the theme unchanged (its hand-tuned shades).
Palette withAccent(const Palette& theme, const QColor& accent);

// WCAG contrast ratio of two colours, from 1 (same) to 21 (black on white). Alpha is ignored.
double contrastRatio(const QColor& a, const QColor& b);

}  // namespace fl::ui
