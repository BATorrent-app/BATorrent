// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "services/discovery/logotone.h"

#include <QImage>

#include <algorithm>

namespace LogoTone {

bool isDark(const QImage &logo)
{
    if (logo.isNull()) return false;
    const QImage img = (logo.width() > 160 ? logo.scaledToWidth(160, Qt::FastTransformation) : logo)
                           .convertToFormat(QImage::Format_ARGB32);
    double weight = 0, seen = 0;
    for (int y = 0; y < img.height(); ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const double a = qAlpha(row[x]) / 255.0;
            if (a < 0.15) continue;
            // the strongest channel, not luminance: that calls a pure red dark
            if (std::max({ qRed(row[x]), qGreen(row[x]), qBlue(row[x]) }) >= 115) seen += a;
            weight += a;
        }
    }
    return weight > 0 && seen / weight < 0.2;
}

} // namespace LogoTone
