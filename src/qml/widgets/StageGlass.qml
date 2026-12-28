// SPDX-License-Identifier: MIT
// Copyright (c) 2024-2026 Mateus Cruz
// See LICENSE file for details

// A card of dark frosted glass over a title's art: the art behind it, blurred
// until only its colour is left, so the card takes the tone of each title.
import QtQuick
import QtQuick.Effects
import "../theme"

Item {
    id: glass
    property string artUrl
    property real artWidth: width       // the art's own box, which starts at the parent's corner
    property real artHeight: height
    property real veil: 0.6
    readonly property real radius: Theme.rad(16)

    // what shows until the art is here, or where effects are not drawn
    Rectangle { anchors.fill: parent; radius: glass.radius; color: Theme.stagePanel }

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
        radius: glass.radius
        visible: false
        layer.enabled: true
    }
    MultiEffect {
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
        maskThresholdMin: 0.5
        maskSpreadAtMin: 1
        opacity: small.status === Image.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.durSlower } }
    }
    Rectangle {
        anchors.fill: parent
        radius: glass.radius
        color: Theme.stageWash(glass.veil)
        border.width: 1
        border.color: Qt.rgba(1, 1, 1, 0.09)
    }
}
