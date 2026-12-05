#pragma once
// PDF engraving of the tablature from the internal musical representation
// (never a screenshot of the GUI). Vector output via QPdfWriter, A4.

#include <filesystem>
#include <string>

#include "core/project.h"

namespace fl {

struct PdfOptions {
    int firstBar = 0;   // 0-based, inclusive
    int lastBar = -1;   // inclusive; -1 = last bar
    std::string appVersion;
};

struct PdfResult {
    int pages = 0;
    int bars = 0;
    int systems = 0;
};

// Requires a QGuiApplication. Throws std::runtime_error on failure.
PdfResult exportPdf(const Project& project, const std::filesystem::path& file, const PdfOptions& options = {});

}  // namespace fl
