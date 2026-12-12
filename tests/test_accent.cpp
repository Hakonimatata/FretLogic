// The accent colour you pick per theme (View > Theme and accent colour).

#include <catch_amalgamated.hpp>

#include "gui/palette.h"

using namespace fl::ui;

namespace {
double lightness(const QColor& c) { return c.lightnessF(); }
}  // namespace

TEST_CASE("accent: every theme offers its own accent, marked, among ten hues", "[accent]") {
    for (const Palette& theme : builtinThemes()) {
        INFO(theme.name.toStdString());
        const auto choices = accentChoices(theme);
        REQUIRE(choices.size() >= 10);
        int defaults = 0;
        for (const AccentChoice& c : choices)
            if (c.themeDefault) {
                ++defaults;
                CHECK(c.color.rgb() == theme.accent.rgb());
            }
        CHECK(defaults == 1);
    }
    REQUIRE(findTheme("graphite") != nullptr);
    CHECK(findTheme("graphite")->name == "Graphite");
    CHECK(findTheme("No such theme") == nullptr);
}

TEST_CASE("accent: the theme's own accent keeps its hand-tuned shades", "[accent]") {
    for (const Palette& theme : builtinThemes()) {
        INFO(theme.name.toStdString());
        for (const QColor& same : {theme.accent, QColor()}) {
            const Palette p = withAccent(theme, same);
            CHECK(p.accent == theme.accent);
            CHECK(p.accentHover == theme.accentHover);
            CHECK(p.accentPressed == theme.accentPressed);
            CHECK(p.onAccent == theme.onAccent);
            CHECK(p.playingBg == theme.playingBg);
            CHECK(p.handleHover == theme.handleHover);
        }
    }
}

TEST_CASE("accent: every offered accent reads on its theme, and text reads on it", "[accent]") {
    for (const Palette& theme : builtinThemes()) {
        for (const AccentChoice& c : accentChoices(theme)) {
            INFO(theme.name.toStdString() << " / " << c.name.toStdString());
            const Palette p = withAccent(theme, c.color);
            CHECK(p.accent.rgb() == c.color.rgb());
            // Accent marks (playhead, slider fill, focus border) against the editor and the panels:
            // WCAG's 3:1 for graphics.
            CHECK(contrastRatio(p.accent, p.surface) >= 3.0);
            CHECK(contrastRatio(p.accent, p.panel) >= 3.0);
            // The label of a main button on the accent: WCAG's 4.5:1 for text. A theme's own accent
            // keeps its hand-picked text colour (Graphite: white on blue, 3.2:1).
            if (!c.themeDefault) CHECK(contrastRatio(p.onAccent, p.accent) >= 4.5);
        }
    }
}

TEST_CASE("accent: the shades follow a new accent", "[accent]") {
    const Palette& studio = *findTheme("Studio");
    const Palette& daylight = *findTheme("Daylight");
    const QColor green(0x4a, 0xde, 0x80), violet(0x7c, 0x3a, 0xed);

    const Palette dark = withAccent(studio, green);
    CHECK(lightness(dark.accentHover) > lightness(dark.accent));
    CHECK(lightness(dark.accentPressed) < lightness(dark.accent));
    CHECK(dark.accentSoft.rgb() == green.rgb());
    CHECK(dark.accentSoft.alpha() == studio.accentSoft.alpha());
    // The playing note's background: a dark wash of the accent, between the window and it.
    CHECK(dark.playingBg.green() > studio.window.green());
    CHECK(lightness(dark.playingBg) < lightness(green));
    CHECK(dark.onAccent == studio.window);         // dark text on a bright green
    CHECK(dark.handleHover == studio.handleHover);  // dark themes: white handle

    const Palette light = withAccent(daylight, violet);
    CHECK(light.onAccent == QColor(Qt::white));  // white text on a deep violet
    CHECK(light.handleHover.rgb() == violet.rgb());
    CHECK(lightness(light.playingBg) > lightness(violet));  // a pale tint on white paper
    // Everything else stays the theme's.
    CHECK(light.window == daylight.window);
    CHECK(light.info == daylight.info);
    CHECK(light.record == daylight.record);
}

TEST_CASE("accent: contrast ratio", "[accent]") {
    CHECK(contrastRatio(Qt::black, Qt::white) == Catch::Approx(21.0).margin(0.01));
    CHECK(contrastRatio(Qt::white, Qt::black) == Catch::Approx(21.0).margin(0.01));
    CHECK(contrastRatio(QColor(0x77, 0x77, 0x77), QColor(0x77, 0x77, 0x77)) == Catch::Approx(1.0));
    CHECK(contrastRatio(QColor(0x76, 0x76, 0x76), Qt::white) == Catch::Approx(4.54).margin(0.02));
}
