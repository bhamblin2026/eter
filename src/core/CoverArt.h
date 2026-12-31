// Az elemhez tárolt borító: kicsinyített JPEG az adatbázisban (Database::itemCover). Csak a program felületén látszik; a hangfájlba,
// a honlapra és a streamre nem kerül ki.
#pragma once
#include <QBuffer>
#include <QByteArray>
#include <QImage>

namespace cover {

inline constexpr int kMaxBytes = 45000;        // base64-ben is elfér a MySQL TEXT mezőjében (64 KB)

inline QByteArray toJpeg(QImage img)
{
    if (img.isNull()) return {};
    if (img.hasAlphaChannel()) {               // az átlátszó rész fehér, nem fekete
        QImage flat(img.size(), QImage::Format_RGB32);
        flat.fill(Qt::white);
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x) {
                const QColor c = img.pixelColor(x, y);
                const int a = c.alpha();
                flat.setPixel(x, y, qRgb((c.red() * a + 255 * (255 - a)) / 255, (c.green() * a + 255 * (255 - a)) / 255, (c.blue() * a + 255 * (255 - a)) / 255));
            }
        img = flat;
    }
    for (int side : {500, 400, 300, 200}) {
        const QImage s = std::max(img.width(), img.height()) > side ? img.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation) : img;
        for (int q : {88, 78, 65}) {
            QByteArray out;
            QBuffer b(&out);
            b.open(QIODevice::WriteOnly);
            if (!s.save(&b, "JPG", q)) return {};
            if (out.size() <= kMaxBytes) return out;
        }
    }
    return {};
}

} // namespace cover
