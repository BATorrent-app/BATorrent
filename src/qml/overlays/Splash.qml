// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// Startup splash: the logo comes together from its own four shapes. The ring of
// the body closes, the wings land on it one after the other, the red arc slides
// in, and one stroke of the wings lifts the bat and opens the name.
//
// The shapes only move, turn and scale evenly. None is bent or recoloured, so
// it is the logo in every frame.
import QtQuick
import QtQuick.Shapes
import "../theme"

Item {
    id: root
    anchors.fill: parent
    z: 10000
    focus: true

    signal finished()

    // Nothing moves with reduced motion, nor on the software renderer, which
    // redraws the whole window for every frame.
    property bool still: Theme.reduceMotion
        || (typeof themeBridge !== "undefined" && themeBridge.softwareRenderer)

    property real clock: 0                                  // ms played so far
    readonly property real endsAt: still ? 1600 : 3000      // then the app shows
    readonly property real t: still ? 2.3 : clock / 1000    // moment of the animation, s
    property bool morphing: false
    property bool playing: true                             // tests hold it to look at one moment

    // one frame at a time: when loading holds the window up, the animation
    // waits instead of skipping ahead
    function advance(ms) {
        root.clock += Math.min(ms, 34)
        if (root.clock >= root.endsAt) root.exit(false)
    }

    readonly property color ground: "#0b090a"
    readonly property color pale: "#e9e9e8"
    readonly property color red: "#e72134"
    readonly property string appVersion:
        (typeof themeBridge !== "undefined" && themeBridge.appVersion) ? themeBridge.appVersion : ""

    // side of the logo's square on screen; everything else follows it
    property real box: Math.max(160, Math.min(400, height * 0.355, width * 0.4))
    readonly property real k: box / 512
    // how far the wings come from, in the logo's units: always from outside the window
    readonly property real travel: Math.max(1500, width / 2 * 1024 / box)

    // The inner edge of both wings is a circle around this point of the logo:
    // turning around it keeps the gap to the body as drawn.
    readonly property real ringX: 512.5
    readonly property real ringY: 397
    readonly property real leftLands: 0.56
    readonly property real rightLands: 0.64

    function span(t, a, b) { return Math.min(1, Math.max(0, (t - a) / (b - a))) }
    function outCubic(u) { return 1 - Math.pow(1 - u, 3) }
    function ease(u) { return u * u * (3 - 2 * u) }
    // what a landing leaves behind: a swing that dies out
    function ringing(t, at, swing, fade) {
        return t < at ? 0 : Math.sin((t - at) / swing * Math.PI) * Math.exp(-(t - at) / fade)
    }
    // [time, value, fast]: fast segments leave at full speed
    function along(t, keys) {
        if (t <= keys[0][0]) return keys[0][1]
        for (var i = 1; i < keys.length; i++) {
            if (t > keys[i][0]) continue
            var u = span(t, keys[i - 1][0], keys[i][0])
            return keys[i - 1][1] + (keys[i][1] - keys[i - 1][1]) * (keys[i][2] ? outCubic(u) : ease(u))
        }
        return keys[keys.length - 1][1]
    }
    // the stroke: wings in degrees around the ring (+ is down), height of the bat
    readonly property var beatKeys: [[1.16, 0], [1.32, -3], [1.46, 6.5, true], [1.72, -2], [1.92, 0.6], [2.08, 0]]
    readonly property var liftKeys: [[1.16, 78], [1.34, 98], [1.56, -15, true], [1.84, 3], [2.02, 0]]

    function wingFar(t, lands) { return 1 - outCubic(span(t, lands - 0.26, lands)) }
    function wingAngle(t, side, lands) {
        return side * (46 * wingFar(t, lands) + along(side < 0 ? t : t - 0.015, beatKeys)
                       + 3.2 * ringing(t, lands, 0.085, 0.08))
    }
    readonly property real batY: along(t, liftKeys)
        + 9 * ringing(t, leftLands, 0.08, 0.08) + 9 * ringing(t, rightLands, 0.08, 0.08)
    readonly property real batScale: 1 - 0.018 * ringing(t, leftLands, 0.07, 0.07)
        - 0.022 * ringing(t, rightLands, 0.07, 0.07)
    readonly property real ringOpen: 184 * outCubic(span(t, 0.04, 0.46))
    readonly property real redOpen: outCubic(span(t, 0.72, 0.92))
    readonly property real nameShut: Math.pow(1 - span(t, 1.38, 1.84), 5)

    component Piece: Shape {
        property alias path: svg.path
        property alias ink: fill.fillColor
        width: 1024; height: 1024
        // its own anti-aliasing: the Windows window has no multisampling
        preferredRendererType: Shape.CurveRenderer
        ShapePath { id: fill; strokeWidth: -1; strokeColor: "transparent"; PathSvg { id: svg } }
    }
    // A slice of the background over the part of a shape that is still to come.
    component Cover: Shape {
        id: cover
        property real cx; property real cy; property real reach
        property real from; property real sweep
        width: 1024; height: 1024
        ShapePath {
            fillColor: root.ground; strokeWidth: -1; strokeColor: "transparent"
            startX: cover.cx; startY: cover.cy
            PathAngleArc {
                centerX: cover.cx; centerY: cover.cy; radiusX: cover.reach; radiusY: cover.reach
                startAngle: cover.from; sweepAngle: cover.sweep; moveToStart: false
            }
            PathLine { x: cover.cx; y: cover.cy }
        }
    }
    component Wing: Piece {
        property int side: -1
        property real at: root.t
        readonly property real lands: side < 0 ? root.leftLands : root.rightLands
        readonly property real far: root.wingFar(at, lands)
        ink: root.pale
        path: side < 0 ? root.leftPath : root.rightPath
        transform: [
            Rotation { origin.x: root.ringX; origin.y: root.ringY; angle: root.wingAngle(at, side, lands) },
            Translate { x: side * root.travel * far; y: 260 * far }
        ]
    }
    // A wing on its way in is a blur, as on film: the same shape at the moments
    // one frame lasts.
    component WingBlur: Repeater {
        id: blur
        property int side: -1
        readonly property real lands: side < 0 ? root.leftLands : root.rightLands
        readonly property bool flying: root.t > lands - 0.26 && root.t < lands
        model: root.still ? 0 : 8
        delegate: Wing {
            required property int index
            side: blur.side
            at: root.t - index / 8 / 120
            opacity: 0.38
            visible: blur.flying
        }
    }

    readonly property string bodyPath: "M538.537 172.298C664.779 188.363 759.287 293.88 742.198 423.784C734.863 479.539 707.18 525.394 668.451 565.101C650.374 583.787 629.569 604.252 613.322 624.2C574.423 671.424 545.56 726.083 528.497 784.838C521.123 810.471 516.378 836.708 514.066 863.255C513.616 868.431 512.363 877.957 512.498 882.893L511.498 882.977C511.627 876.689 510.771 868.185 510.168 861.839C507.609 835.434 502.677 809.312 495.431 783.792C479.504 727.629 452.421 675.252 415.801 629.788C385.628 592.402 347.846 560.946 320.014 521.882C300.016 493.815 287.288 458.143 282.392 424.21C274.164 367.065 289.165 309.006 324.044 262.999C362.966 211.053 418.716 181.898 482.267 172.802L481.603 173.925C461.232 180.122 448.23 184.205 429.764 194.352C309.464 260.459 292.068 430.182 421.943 498.427C439.331 507.564 451.987 512.123 470.779 517.383C457.444 486.212 450.765 456.914 454.173 422.612C454.617 418.143 456.442 407.396 457.908 403.247C460.184 421.457 463.685 434.427 475.872 448.056C507.285 483.188 556.318 459.786 563.655 417.429C564.712 411.326 564.974 406.556 565.171 400.511C572.759 428.935 571.532 460.603 563.225 488.761C560.243 498.873 556.389 508.149 552.36 517.883C615.516 501.141 670.624 461.1 687.723 395.01C699.394 349.898 690.019 301.639 665.831 262.163C636.392 214.115 592.182 186.363 538.242 172.686L538.537 172.298Z"
    readonly property string leftPath: "M82.9909 682.051C78.2625 660.041 75.0019 626.663 74.4772 603.623C72.0046 477.587 120.087 355.806 207.994 265.454C269.472 201.792 349.451 159.128 436.565 143.524C452.471 140.661 473.891 137.869 490.114 137.493L489.501 138.553C485.347 138.269 469.916 140.988 465.142 141.934C422.892 149.917 383.041 167.501 348.665 193.33C293.641 234.87 257.179 293.616 247.752 362.231C240.624 415.946 251.007 470.528 277.361 517.874C282.571 527.37 287.836 536.391 294.4 545.028C273.07 541.15 254.256 537.224 232.504 537.504C190.645 537.659 150.632 554.756 121.587 584.899C93.9304 613.43 82.393 642.632 82.9909 682.051Z"
    readonly property string rightPath: "M534.008 137.411C648.749 143.524 756.122 195.847 831.643 282.447C893.601 351.834 933.363 438.184 945.804 530.371C953.541 586.098 951.051 624.449 940.261 678.953C938.082 638.28 921.564 603.747 891.269 576.48C860.592 549.066 820.214 535.078 779.153 537.64C763.925 538.481 746.282 541.63 731.301 544.334C741.532 527.187 750.581 512.126 758.617 493.701C780.31 443.799 784.814 388.106 771.423 335.366C754.467 268.442 708.694 211.261 649.676 176.269C619.513 158.283 586.193 146.22 551.507 140.729C548.971 140.316 537.277 138.311 535.296 138.521L534.008 137.411Z"
    readonly property string redPath: "M773.437 568.224C776.099 568.239 778.762 568.296 781.422 568.394C820.72 569.914 859.997 587.145 886.575 616.213C907.716 639.336 921.992 671.567 924.975 702.732C926.28 716.369 925.819 728.73 925.218 742.334C922.542 726.099 919.874 713.612 913.579 698.268C897.264 658.508 865.646 631.714 826.624 615.746C806.49 607.891 785.041 603.954 763.429 604.148C723.603 604.615 685.029 618.138 653.63 642.643C639.783 653.35 630.708 662.582 618.592 674.951C631.201 655.204 637.335 643.058 654.416 625.385C689.089 589.512 722.723 569.75 773.437 568.224Z"

    // the parts overlap their covers, so the splash has to fade as one picture
    layer.enabled: root.morphing

    Rectangle { anchors.fill: parent; color: root.ground }

    Item {
        id: bat
        objectName: "bat"
        width: 1024; height: 1024
        x: root.width / 2 - 512
        y: root.height / 2 - 512 + (root.batY - 80) * root.k
        scale: root.box / 1024 * root.batScale

        Item {
            objectName: "redArc"
            width: 1024; height: 1024
            visible: root.redOpen > 0
            transform: Rotation { origin.x: root.ringX; origin.y: root.ringY; angle: root.along(root.t - 0.015, root.beatKeys) }
            Piece { path: root.redPath; ink: root.red }
            Cover {
                objectName: "redCover"
                visible: root.redOpen < 1
                cx: 765; cy: 757; reach: 280
                from: -152 + 160 * root.redOpen; sweep: 30 - from
            }
        }
        Item {
            objectName: "body"
            width: 1024; height: 1024
            visible: root.ringOpen > 0
            transform: Scale {
                readonly property real s: 1 + 0.22 * Math.pow(2, -10 * root.span(root.t, 0.04, 0.5))
                    * (root.t < 0.5 ? 1 : 0)
                origin.x: 512; origin.y: 560; xScale: s; yScale: s
            }
            Piece { path: root.bodyPath; ink: root.pale }
            Cover {
                objectName: "bodyCover"
                visible: root.ringOpen < 180
                cx: root.ringX; cy: root.ringY; reach: 520
                from: 90 + root.ringOpen; sweep: 360 - 2 * root.ringOpen
            }
        }
        WingBlur { side: -1 }
        WingBlur { side: 1 }
        Wing { objectName: "leftWing"; side: -1; visible: root.t >= root.leftLands }
        Wing { objectName: "rightWing"; side: 1; visible: root.t >= root.rightLands }
    }

    // The name in two blocks that open from under the tail, like the wings.
    Item {
        id: nameRow
        objectName: "name"
        visible: root.nameShut < 1
        width: batText.implicitWidth + orrentText.implicitWidth
        height: batText.implicitHeight
        x: (root.width - width) / 2
        y: root.height / 2 + 188 * root.k - height / 2

        Item {
            // the arm of the T reaches over the o once both stand still
            width: batText.implicitWidth + 14 * root.k * root.span(root.t, 1.6, 1.7)
            height: parent.height
            clip: root.nameShut > 0
            z: 1
            Text {
                id: batText
                objectName: "nameLeft"
                x: root.nameShut * implicitWidth
                text: "BAT"; color: "#e5332b"
                font.pixelSize: Math.round(82 * root.k); font.family: "New Rocker"
            }
        }
        Item {
            x: batText.implicitWidth
            width: orrentText.implicitWidth; height: parent.height
            clip: root.nameShut > 0
            Text {
                id: orrentText
                objectName: "nameRight"
                x: -root.nameShut * implicitWidth
                text: "orrent"; color: "#f3f3f4"
                font.pixelSize: Math.round(82 * root.k); font.family: "New Rocker"
            }
        }
    }

    Text {
        objectName: "version"
        anchors.horizontalCenter: parent.horizontalCenter
        y: root.height / 2 + 268 * root.k - height / 2
        visible: root.appVersion.length > 0
        text: "v" + root.appVersion
        color: "#827d84"; font.pixelSize: Math.max(12, Math.round(23 * root.k)); font.weight: Font.DemiBold
        font.letterSpacing: 0.5; font.family: Theme.fontSans; font.features: Theme.tnum
        opacity: root.span(root.t, 1.78, 2.18)
    }

    FrameAnimation {
        running: root.playing && root.visible && !root.morphing
        onTriggered: root.advance(frameTime * 1000)
    }

    function exit(quick) {
        if (root.morphing) return
        root.morphing = true
        fadeOut.duration = quick ? Theme.durSlow : 500
        fadeOut.start()
    }
    NumberAnimation {
        id: fadeOut
        target: root; property: "opacity"; to: 0
        easing.type: Theme.easeIn
        onFinished: root.finished()
    }

    MouseArea { anchors.fill: parent; onClicked: root.exit(true) }
    Keys.onPressed: function(e) { root.exit(true); e.accepted = true }
}
