// SPDX-License-Identifier: MIT
// An ultrawide tester saw a film with bars on all four sides: a 2.39:1 film in
// a 16:9 file, fitted by its frame. Fit and fill now size the picture inside
// the bars, and "fill" on the frame, which cut the picture, is not what fit does.

import QtQuick
import QtTest
import "qrc:/src/qml/player/VideoFit.js" as VideoFit

TestCase {
    name: "VideoFit"

    // 1920x1080 frame, picture 1920x804 (2.39:1) from row 138
    readonly property var scope: Qt.rect(0, 138 / 1080, 1, 804 / 1080)

    function test_ultrawideShowsTheFilmEdgeToEdge() {
        var r = VideoFit.placeOverBars("fit", 2560, 1080, 1920, 1080, scope)
        verify(r !== null)
        // the picture's own box lands on the window: no side bars, nothing cut
        var picTop = r.y + scope.y * r.height
        var picBottom = picTop + scope.height * r.height
        var picLeft = r.x, picRight = r.x + r.width
        // 2.39 in a 2.37 window: edge to edge, a few rows to spare
        fuzzyCompare(picLeft, 0, 0.5)
        fuzzyCompare(picRight, 2560, 0.5)
        verify(picTop >= -0.5 && picTop < 6)
        verify(picBottom <= 1080.5 && picBottom > 1074)
    }

    function test_fitNeverCutsThePicture() {
        // a 16:9 screen: the film fits by width, its own bars are not added to
        var r = VideoFit.placeOverBars("fit", 1920, 1080, 1920, 1080, scope)
        var picTop = r.y + scope.y * r.height
        fuzzyCompare(r.width, 1920, 0.5)
        verify(picTop >= -0.5)
        verify(picTop + scope.height * r.height <= 1080.5)
    }

    function test_fillCoversTheWindowWithPicture() {
        var r = VideoFit.placeOverBars("fill", 1920, 1080, 1920, 1080, scope)
        var picTop = r.y + scope.y * r.height
        verify(picTop <= 0.5)
        verify(picTop + scope.height * r.height >= 1079.5)
        verify(r.x <= 0.5 && r.x + r.width >= 1919.5)
    }

    function test_nothingToDo() {
        compare(VideoFit.placeOverBars("fit", 2560, 1080, 1920, 1080, Qt.rect(0, 0, 1, 1)), null)
        compare(VideoFit.placeOverBars("stretch", 2560, 1080, 1920, 1080, scope), null)
        compare(VideoFit.placeOverBars("16:9", 2560, 1080, 1920, 1080, scope), null)
        compare(VideoFit.placeOverBars("fit", 2560, 1080, 0, 0, scope), null)
        compare(VideoFit.placeOverBars("fit", 0, 0, 1920, 1080, scope), null)
        compare(VideoFit.placeOverBars("fit", 2560, 1080, 1920, 1080, null), null)
    }
}
