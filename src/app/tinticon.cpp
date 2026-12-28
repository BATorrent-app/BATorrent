// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#include "app/tinticon.h"

#include <QCache>
#include <QImageReader>
#include <QPainter>
#include <QQuickWindow>
#include <QSGImageNode>

TintIcon::TintIcon(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
}

void TintIcon::redraw()
{
    m_changed = true;
    update();
}

void TintIcon::setSource(const QUrl &u)
{
    if (u == m_source) return;
    m_source = u;
    redraw();
    emit sourceChanged();
}

void TintIcon::setTint(const QColor &c)
{
    if (c == m_tint) return;
    m_tint = c;
    redraw();
    emit tintChanged();
}

void TintIcon::setPixels(int px)
{
    if (px == m_pixels) return;
    m_pixels = px;
    redraw();
    emit pixelsChanged();
}

void TintIcon::geometryChange(const QRectF &now, const QRectF &before)
{
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) update();
}

QImage TintIcon::drawing(const QUrl &source, int px)
{
    if (source.isEmpty() || px <= 0) return {};
    const QString path = source.scheme() == QLatin1String("qrc") ? QLatin1Char(':') + source.path()
                       : source.isLocalFile() ? source.toLocalFile() : source.path();
    QImageReader reader(path);
    const QSize natural = reader.size();
    if (natural.isValid() && !natural.isEmpty())
        reader.setScaledSize(natural.scaled(px, px, Qt::KeepAspectRatio));
    const QImage read = reader.read();
    if (read.isNull()) {
        qWarning().noquote() << "[icon] cannot read" << source.toString() << reader.errorString();
        return {};
    }
    QImage square(px, px, QImage::Format_ARGB32_Premultiplied);
    square.fill(Qt::transparent);
    QPainter p(&square);
    p.drawImage((px - read.width()) / 2, (px - read.height()) / 2, read);
    p.end();
    return square;
}

QImage TintIcon::tinted(const QImage &drawing, const QColor &tint)
{
    QImage out = drawing.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const float tr = tint.redF(), tg = tint.greenF(), tb = tint.blueF(), ta = tint.alphaF();
    for (int y = 0; y < out.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < out.width(); ++x) {
            const QRgb c = line[x];
            if (qAlpha(c) == 0) continue;
            const float light = 0.299f * qRed(c) + 0.587f * qGreen(c) + 0.114f * qBlue(c);
            line[x] = qRgba(qRound(qRed(c) * (1 - ta) + light * tr * ta),
                            qRound(qGreen(c) * (1 - ta) + light * tg * ta),
                            qRound(qBlue(c) * (1 - ta) + light * tb * ta), qAlpha(c));
        }
    }
    return out;
}

QSGNode *TintIcon::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGImageNode *>(old);
    if (m_changed || !node) {
        // One read per file and size, whatever number of icons show it. Each
        // window may draw on a thread of its own.
        static thread_local QCache<QString, QImage> drawings(300);
        const QString key = m_source.toString() + QLatin1Char('|') + QString::number(m_pixels);
        if (!drawings.contains(key)) drawings.insert(key, new QImage(drawing(m_source, m_pixels)));
        const QImage *plain = drawings.object(key);
        if (!plain || plain->isNull() || width() <= 0 || height() <= 0) {
            delete node;
            return nullptr;
        }
        QSGTexture *texture = window()->createTextureFromImage(
            tinted(*plain, m_tint),
            QQuickWindow::CreateTextureOptions(QQuickWindow::TextureHasAlphaChannel) | QQuickWindow::TextureCanUseAtlas);
        if (!node) {
            node = window()->createImageNode();
            node->setOwnsTexture(true);
            node->setFiltering(QSGTexture::Linear);
        }
        node->setTexture(texture);
        node->setSourceRect(QRectF(QPointF(0, 0), texture->textureSize()));
        m_changed = false;
    }
    const qreal side = qMin(width(), height());
    node->setRect((width() - side) / 2, (height() - side) / 2, side, side);
    return node;
}
