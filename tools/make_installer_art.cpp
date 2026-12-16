// Writes the installer artwork (resources/installer/) from the vector logo in
// src/gui/icons.cpp, in the sizes Inno Setup picks from for each display scale:
//   wizard-<w>.png  the tall image on the Welcome and Finished pages (aspect 164:314)
//   small-<s>.png   the logo in the top-right corner of the other pages (square)
// Run: cmake --build build --target installer_art
#include <QApplication>
#include <QDir>
#include <QFont>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <cstdio>

#include "gui/icons.h"

namespace {

const QColor kCoral(0xff, 0x6b, 0x57);  // the brand colour (the logo's F, Charcoal's accent)
const QColor kText(0xec, 0xea, 0xe8);
const QColor kMuted(0x9e, 0x9b, 0x9c);

QFont font(double px, QFont::Weight weight) {
    QFont f("Segoe UI");
    f.setPixelSize(std::max(1, static_cast<int>(px + 0.5)));
    f.setWeight(weight);
    f.setHintingPreference(QFont::PreferNoHinting);
    return f;
}

// The tall side image, drawn in a 202-unit-wide design space (Inno's 100 % size).
QImage wizardImage(int w, int h) {
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const double s = w / 202.0;
    const double W = 202, H = h / s;
    p.scale(s, s);

    // Background: charcoal, lighter at the top, with a warm glow behind the fretboard.
    QLinearGradient bg(0, 0, 0, H);
    bg.setColorAt(0, QColor(0x2d, 0x2d, 0x31));
    bg.setColorAt(1, QColor(0x12, 0x12, 0x14));
    p.fillRect(QRectF(0, 0, W, H), bg);
    QRadialGradient glow(QPointF(W * 0.62, H * 0.80), W * 1.05);
    QColor g0 = kCoral;
    g0.setAlpha(46);
    QColor g1 = kCoral;
    g1.setAlpha(0);
    glow.setColorAt(0, g0);
    glow.setColorAt(1, g1);
    p.fillRect(QRectF(0, 0, W, H), glow);

    // A fretboard seen from the player's side, running down the lower half.
    const double neckTop = H * 0.53;
    const double x0 = 38, x1 = 164;
    auto stringX = [&](int i) { return x0 + i * (x1 - x0) / 5.0; };  // 0 = low E (left)
    // Frets get closer together towards the body, as on a guitar.
    double frets[7];
    frets[0] = neckTop + 10;
    double gap = (H - frets[0]) / 4.6;
    for (int f = 1; f < 7; ++f) {
        frets[f] = frets[f - 1] + gap;
        gap *= 0.89;
    }
    // Drawn on its own layer, which a soft mask fades in at the top and out at the edges.
    QImage layer(w, h, QImage::Format_ARGB32_Premultiplied);
    layer.fill(Qt::transparent);
    {
        QPainter lp(&layer);
        lp.setRenderHint(QPainter::Antialiasing);
        lp.scale(s, s);
        lp.setPen(QPen(QColor(0xc6, 0xc6, 0xcb, 160), 3.0, Qt::SolidLine, Qt::FlatCap));
        lp.drawLine(QPointF(x0 - 12, frets[0]), QPointF(x1 + 12, frets[0]));  // nut
        lp.setPen(QPen(QColor(0x6e, 0x6e, 0x76, 170), 1.2));
        for (int f = 1; f < 7; ++f) lp.drawLine(QPointF(x0 - 12, frets[f]), QPointF(x1 + 12, frets[f]));
        lp.setPen(Qt::NoPen);
        lp.setBrush(QColor(0x6e, 0x6e, 0x76, 120));
        for (int f : {3, 5}) lp.drawEllipse(QPointF((x0 + x1) / 2, (frets[f - 1] + frets[f]) / 2), 3.2, 3.2);  // inlays
        for (int i = 0; i < 6; ++i) {
            lp.setPen(QPen(QColor(0x8e, 0x8e, 0x95, 150), 1.5 - i * 0.16));
            lp.drawLine(QPointF(stringX(i), neckTop - 30), QPointF(stringX(i), H + 2));
        }
    }
    {  // the mask: a vertical fade times a horizontal one
        QImage mask(w, h, QImage::Format_ARGB32_Premultiplied);
        mask.fill(Qt::transparent);
        QPainter mp(&mask);
        mp.scale(s, s);
        QLinearGradient vert(0, neckTop - 30, 0, H);
        vert.setColorAt(0, QColor(0, 0, 0, 0));
        vert.setColorAt(0.22, QColor(0, 0, 0, 255));
        vert.setColorAt(0.72, QColor(0, 0, 0, 255));
        vert.setColorAt(1, QColor(0, 0, 0, 60));
        mp.fillRect(QRectF(0, 0, W, H), vert);
        mp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        QLinearGradient horiz(0, 0, W, 0);  // soft left and right edges
        horiz.setColorAt(0, QColor(0, 0, 0, 0));
        horiz.setColorAt(0.14, QColor(0, 0, 0, 255));
        horiz.setColorAt(0.86, QColor(0, 0, 0, 255));
        horiz.setColorAt(1, QColor(0, 0, 0, 0));
        mp.fillRect(QRectF(0, 0, W, H), horiz);
        mp.end();
        QPainter lp(&layer);
        lp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        lp.drawImage(0, 0, mask);
    }
    p.save();
    p.resetTransform();
    p.drawImage(0, 0, layer);
    p.restore();
    // A fingering path in coral: three dots joined, with a soft halo.
    const QPointF dots[] = {{stringX(1), (frets[1] + frets[2]) / 2},
                            {stringX(3), (frets[2] + frets[3]) / 2},
                            {stringX(5), (frets[3] + frets[4]) / 2}};
    QColor halo = kCoral;
    for (int r = 4; r >= 1; --r) {
        halo.setAlpha(14);
        p.setPen(QPen(halo, 3.4 + r * 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(dots, 3);
    }
    p.setPen(QPen(kCoral, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(dots, 3);
    p.setPen(Qt::NoPen);
    for (const auto& d : dots) {
        QRadialGradient dg(d, 11);
        QColor a = kCoral;
        a.setAlpha(90);
        QColor b = kCoral;
        b.setAlpha(0);
        dg.setColorAt(0, a);
        dg.setColorAt(1, b);
        p.setBrush(dg);
        p.drawEllipse(d, 11, 11);
        p.setBrush(kCoral);
        p.drawEllipse(d, 5.6, 5.6);
        p.setBrush(QColor(255, 222, 214, 170));
        p.drawEllipse(d - QPointF(1.6, 1.6), 1.6, 1.6);
    }
    // Logo, wordmark and tagline.
    const double logo = 76;
    const QImage icon = fl::ui::appIconImage(static_cast<int>(logo * s * 2));  // supersampled
    p.drawImage(QRectF((W - logo) / 2, H * 0.085, logo, logo), icon);
    const double wordY = H * 0.085 + logo + 30;
    const QFont wf = font(27, QFont::DemiBold);
    p.setFont(wf);
    const QFontMetricsF fm(wf);
    const QString a = "Fret", b = "Logic";
    const double total = fm.horizontalAdvance(a + b);
    const double left = (W - total) / 2;
    p.setPen(kText);
    p.drawText(QPointF(left, wordY), a);
    p.setPen(kCoral);
    p.drawText(QPointF(left + fm.horizontalAdvance(a), wordY), b);
    p.setFont(font(10.5, QFont::Normal));
    p.setPen(kMuted);
    p.drawText(QRectF(10, wordY + 8, W - 20, 40), Qt::AlignHCenter | Qt::AlignTop,
               "Guitar transcription\nand tab studio");
    return img;
}

bool save(const QImage& img, const QString& path) {
    if (img.save(path)) {
        std::printf("wrote %s (%dx%d)\n", qPrintable(QDir::toNativeSeparators(path)), img.width(), img.height());
        return true;
    }
    std::fprintf(stderr, "cannot write %s\n", qPrintable(path));
    return false;
}

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    if (argc < 2) {
        std::fprintf(stderr, "usage: fl_make_installer_art <out-dir>\n");
        return 2;
    }
    const QDir dir(QString::fromLocal8Bit(argv[1]));
    if (!QDir().mkpath(dir.path())) return 1;
    // Image-area sizes Inno Setup 6.6+ uses at 100 % ... 250 % (see the WizardImageFile help).
    const int wide[][2] = {{202, 386}, {269, 515}, {336, 643}, {403, 772}, {430, 824}, {534, 1022}};
    for (const auto& sz : wide)
        if (!save(wizardImage(sz[0], sz[1]), dir.filePath(QString("wizard-%1.png").arg(sz[0])))) return 1;
    for (int sz : {58, 77, 97, 116, 124, 159})
        if (!save(fl::ui::appIconImage(sz), dir.filePath(QString("small-%1.png").arg(sz)))) return 1;
    return 0;
}
