#pragma once
// PDF engraving of the tablature from the internal musical representation
// (never a screenshot of the GUI). Vector output via QPdfWriter, A4.

#include <filesystem>
#include <string>

#include "core/project.h"
#include "tab/repeats.h"

namespace fl {

struct PdfOptions {
    int firstBar = 0;   // 0-based, inclusive
    int lastBar = -1;   // inclusive; -1 = last bar
    // Bars that print exactly alike are written once between repeat signs (tab/repeats.h).
    bool condenseRepeats = false;
    int repeatTolerance = 0;  // also fold bars that differ in at most this many notes
    // A section that comes back later: written out, marked "= bars 9-12", or "play bars 9-12".
    EarlierSections earlierSections = EarlierSections::Mark;
    int barsPerRow = 0;       // bars in each row; 0 = as many as fit
    bool rhythm = true;       // note values (stems, beams, rests) under the staff
    std::string appVersion;
};

struct PdfResult {
    int pages = 0;
    int bars = 0;  // bars of the song (or range)
    int systems = 0;
    int printedBars = 0;  // fewer than bars when repeats were condensed
};

// Requires a QGuiApplication. Throws std::runtime_error on failure.
PdfResult exportPdf(const Project& project, const std::filesystem::path& file, const PdfOptions& options = {});

}  // namespace fl
