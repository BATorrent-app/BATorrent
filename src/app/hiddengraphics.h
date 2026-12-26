// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

#ifndef BATORRENT_HIDDENGRAPHICS_H
#define BATORRENT_HIDDENGRAPHICS_H

#include <QEvent>
#include <QObject>
#include <QQuickWindow>

// A hidden QQuickWindow keeps its textures, its scene and its Direct3D device,
// so that showing it again is a little faster. This app sits in the tray for
// days: the main window held some 70 MB of video memory there, and so did every
// window opened once and closed (issue #46). With this installed on the
// application, a window gives all of it back when it is hidden and builds it
// again when shown.
class HiddenGraphics : public QObject
{
public:
    using QObject::QObject;

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        // sent as the native window is made, before anything is drawn in it
        if (event->type() == QEvent::PlatformSurface) {
            if (auto *w = qobject_cast<QQuickWindow *>(watched)) {
                w->setPersistentGraphics(false);
                w->setPersistentSceneGraph(false);
            }
        }
        return false;
    }
};

#endif
