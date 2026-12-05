// Writes the application icon (resources/fretlogic.ico) from the vector logo in
// src/gui/icons.cpp. ICO entries are stored as PNG (supported since Windows Vista).
#include <QApplication>
#include <QBuffer>
#include <QFile>
#include <QImage>
#include <cstdio>

#include "gui/icons.h"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    if (argc < 2) {
        std::fprintf(stderr, "usage: fl_make_icon <out.ico> [out.png]\n");
        return 2;
    }
    const int sizes[] = {16, 20, 24, 32, 40, 48, 64, 128, 256};
    std::vector<QByteArray> pngs;
    for (int s : sizes) {
        QByteArray bytes;
        QBuffer buf(&bytes);
        buf.open(QIODevice::WriteOnly);
        fl::ui::appIconImage(s).save(&buf, "PNG");
        pngs.push_back(bytes);
    }
    QByteArray ico;
    auto u16 = [&](int v) { ico.append(char(v & 0xFF)).append(char((v >> 8) & 0xFF)); };
    auto u32 = [&](quint32 v) { for (int i = 0; i < 4; ++i) ico.append(char((v >> (8 * i)) & 0xFF)); };
    u16(0); u16(1); u16(static_cast<int>(pngs.size()));
    quint32 offset = 6 + 16 * static_cast<quint32>(pngs.size());
    for (size_t i = 0; i < pngs.size(); ++i) {
        const int s = sizes[i];
        ico.append(char(s >= 256 ? 0 : s)).append(char(s >= 256 ? 0 : s)).append(char(0)).append(char(0));
        u16(1); u16(32);
        u32(static_cast<quint32>(pngs[i].size()));
        u32(offset);
        offset += static_cast<quint32>(pngs[i].size());
    }
    for (const auto& p : pngs) ico.append(p);
    QFile f(QString::fromLocal8Bit(argv[1]));
    if (!f.open(QIODevice::WriteOnly)) return 1;
    f.write(ico);
    if (argc > 2) fl::ui::appIconImage(512).save(QString::fromLocal8Bit(argv[2]));
    return 0;
}
