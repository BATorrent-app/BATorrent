// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// The side of a title's art that carries a list: the art loses focus and
// darkens towards the edge of the page, so the list has a quiet ground in the
// title's own colours and no box begins anywhere.
import QtQuick
import QtQuick.Effects
import "../theme"

Item {
    id: glass
    property string artUrl
    property real artWidth: width       // the art's own box, which starts at the parent's corner
    property real artHeight: height
    property real veil: 0.66
    property real feather: 240          // how far it takes to come in, from the left

    // alpha along the way in: slow at both ends, so neither shows as a line
    component Ramp: Gradient {
        id: ramp
        property color ink: "white"
        readonly property real end: glass.width > 0 ? Math.min(1, glass.feather / glass.width) : 1
        function at(a) { return Qt.rgba(ink.r, ink.g, ink.b, ink.a * a) }
        orientation: Gradient.Horizontal
        GradientStop { position: 0; color: ramp.at(0) }
        GradientStop { position: ramp.end * 0.25; color: ramp.at(0.16) }
        GradientStop { position: ramp.end * 0.5; color: ramp.at(0.5) }
        GradientStop { position: ramp.end * 0.75; color: ramp.at(0.84) }
        GradientStop { position: ramp.end; color: ramp.at(1) }
    }

    Item {
        id: behind
        anchors.fill: parent
        clip: true
        visible: false
        layer.enabled: true
        Image {
            id: small
            x: -glass.x
            y: -glass.y
            width: glass.artWidth
            height: glass.artHeight
            // a thumbnail is plenty for a blur
            source: glass.artUrl.replace("/t/p/w1280/", "/t/p/w300/")
            sourceSize.width: 300
            fillMode: Image.PreserveAspectCrop
            verticalAlignment: Image.AlignTop
            asynchronous: true
        }
    }
    Rectangle {
        id: shape
        anchors.fill: parent
        visible: false
        layer.enabled: true
        gradient: Ramp {}
    }
    MultiEffect {
        objectName: "frost"
        anchors.fill: parent
        source: behind
        blurEnabled: true
        blur: 1
        blurMax: 64
        blurMultiplier: 1.5
        saturation: 0.25
        autoPaddingEnabled: false
        maskEnabled: true
        maskSource: shape
        maskThresholdMin: 0.5       // with a spread of 1: the mask as it is, 0 to 1
        maskSpreadAtMin: 1
        opacity: small.status === Image.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.durSlower } }
    }
    // also what the list stands on until the art is here
    Rectangle {
        objectName: "shade"
        anchors.fill: parent
        gradient: Ramp { ink: Theme.stageWash(glass.veil) }
    }
}
