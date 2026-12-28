// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef TINTICON_H
#define TINTICON_H

#include <QColor>
#include <QImage>
#include <QQuickItem>
#include <QUrl>

// A small icon in one colour, drawn as a plain image. The interface has some
// four hundred; as a layer under a MultiEffect each held about 270 KB, against
// 3 KB for an image.
class TintIcon : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(QColor tint READ tint WRITE setTint NOTIFY tintChanged)
    Q_PROPERTY(int pixels READ pixels WRITE setPixels NOTIFY pixelsChanged)   // side it is drawn at
public:
    explicit TintIcon(QQuickItem *parent = nullptr);

    QUrl source() const { return m_source; }
    QColor tint() const { return m_tint; }
    int pixels() const { return m_pixels; }
    void setSource(const QUrl &u);
    void setTint(const QColor &c);
    void setPixels(int px);

    // The file's drawing in the middle of a px by px square; null if unreadable.
    static QImage drawing(const QUrl &source, int px);
    // Its light and dark kept, in the tint's colour, by as much as the tint is opaque.
    static QImage tinted(const QImage &drawing, const QColor &tint);

signals:
    void sourceChanged();
    void tintChanged();
    void pixelsChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &now, const QRectF &before) override;

private:
    void redraw();
    QUrl m_source;
    QColor m_tint = Qt::white;
    int m_pixels = 32;
    bool m_changed = true;
};

#endif
