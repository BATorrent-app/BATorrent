// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details
//
// Issue #46: hidden in the tray, the app still held its video memory. A hidden
// window has to give its graphics back, and draw again when shown.
// Qt's Null backend stands in for the GPU: the app's render loop, no device.

#include <catch2/catch_test_macros.hpp>

#include "app/hiddengraphics.h"

#include <QGuiApplication>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTest>

namespace {

QGuiApplication &app()
{
    static QGuiApplication *a = [] {
        static int argc = 1;
        static char arg0[] = "test_hiddengraphics";
        static char *argv[] = { arg0, nullptr };
        qputenv("QT_QPA_PLATFORM", "offscreen");
        // offscreen falls back to Qt's software renderer, which keeps nothing
        // to begin with: ask for the GPU path, and for the app's render loop
        qputenv("QT_QUICK_BACKEND", "rhi");
        qputenv("QSG_RENDER_LOOP", "threaded");
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Null);
        return new QGuiApplication(argc, argv);
    }();
    return *a;
}

struct Shown {
    QQuickWindow window;
    QSignalSpy frames{&window, &QQuickWindow::frameSwapped};
    QSignalSpy released{&window, &QQuickWindow::sceneGraphInvalidated};

    bool showAndDraw()
    {
        frames.clear();
        window.resize(64, 64);
        window.show();
        window.update();
        return QTest::qWaitFor([this] { return !frames.isEmpty(); }, 5000);
    }
};

} // namespace

TEST_CASE("a hidden window gives its graphics back and draws again when shown", "[app][graphics]")
{
    app();
    HiddenGraphics filter;
    app().installEventFilter(&filter);

    Shown s;
    REQUIRE(s.showAndDraw());
    CHECK(s.released.isEmpty());

    s.window.hide();
    CHECK(QTest::qWaitFor([&] { return !s.released.isEmpty(); }, 5000));
    CHECK_FALSE(s.window.isSceneGraphInitialized());

    // back from the tray, more than once
    for (int i = 0; i < 2; ++i) {
        CHECK(s.showAndDraw());
        CHECK(s.window.isSceneGraphInitialized());
        s.released.clear();
        s.window.hide();
        CHECK(QTest::qWaitFor([&] { return !s.released.isEmpty(); }, 5000));
    }
}

// What the filter is for: if Qt starts releasing by itself, this fails and the
// filter can go.
TEST_CASE("without it Qt keeps a hidden window's graphics", "[app][graphics]")
{
    app();
    Shown s;
    REQUIRE(s.showAndDraw());
    s.window.hide();
    QTest::qWait(300);
    CHECK(s.released.isEmpty());
    CHECK(s.window.isSceneGraphInitialized());
}
