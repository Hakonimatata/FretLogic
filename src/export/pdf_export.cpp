#include "export/pdf_export.h"

#include <QFile>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <stdexcept>

#include "app/editing.h"
#include "core/paths.h"
#include "export/tab_layout.h"

namespace fl {

PdfResult exportPdf(const Project& project, const std::filesystem::path& file, const PdfOptions& options) {
    LayoutOptions lo;
    lo.firstBar = options.firstBar;
    lo.lastBar = options.lastBar;
    lo.condenseRepeats = options.condenseRepeats;
    lo.repeatTolerance = options.repeatTolerance;
    lo.earlierSections = options.earlierSections;
    lo.barsPerRow = options.barsPerRow;
    lo.rhythm = options.rhythm;
    // Notes hidden by the confidence filter are not printed.
    const TabLayout layout(project, soundingNotes(project), lo);  // muted notes are left out
    if (layout.barCount() == 0) throw std::runtime_error("Nothing to export");

    QPdfWriter writer(QString::fromStdWString(file.wstring()));
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter);
    writer.setResolution(600);
    writer.setTitle(QString::fromStdString(project.title));
    writer.setCreator(QString::fromStdString("FretLogic " + options.appVersion));
    QPainter painter;
    if (!painter.begin(&writer)) throw std::runtime_error("Cannot write PDF: " + pathToUtf8(file));
    painter.setRenderHint(QPainter::Antialiasing);
    const double pxPerMm = writer.resolution() / 25.4;
    const EngraveStyle style;  // black on white
    for (int pg = 0; pg < layout.pageCount(); ++pg) {
        if (pg > 0) writer.newPage();
        layout.paintPage(painter, pg, pxPerMm, style);
    }
    painter.end();
    if (!QFile::exists(QString::fromStdWString(file.wstring()))) throw std::runtime_error("PDF was not written");
    return PdfResult{layout.pageCount(), layout.songBarCount(), layout.systemCount(), layout.barCount()};
}

}  // namespace fl
